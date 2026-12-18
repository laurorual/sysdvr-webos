#include "sft/protocol.h"
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int failures = 0;

static void assert_case(int cond, const char *name)
{
    if (!cond) { fprintf(stderr, "FAIL: %s\n", name); failures++; }
}

static void put16(unsigned char *b, int off, unsigned short v)
{
    b[off] = (unsigned char)v;
    b[off + 1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *b, int off, unsigned int v)
{
    for (int i = 0; i < 4; ++i) b[off + i] = (unsigned char)(v >> (8*i));
}

static sft_packet_header hdr(unsigned short flags, unsigned int w,
                             unsigned int h, unsigned int len)
{
    unsigned char raw[SFT_HEADER_SIZE] = {0};
    sft_packet_header out = {0};
    put32(raw, 0, SFT_MAGIC);
    put16(raw, 4, SFT_PROTOCOL_VERSION);
    put16(raw, 6, flags);
    put32(raw, 8, w); put32(raw, 12, h); put32(raw, 20, len);
    put32(raw, 28, 123);
    assert_case(sft_parse_header(raw, &out) == 0, "parse header");
    return out;
}

static void raw_header(unsigned char raw[SFT_HEADER_SIZE], unsigned short flags,
                       unsigned int w, unsigned int h, unsigned int len)
{
    memset(raw, 0, SFT_HEADER_SIZE);
    put32(raw, 0, SFT_MAGIC);
    put16(raw, 4, SFT_PROTOCOL_VERSION);
    put16(raw, 6, flags);
    put32(raw, 8, w); put32(raw, 12, h); put32(raw, 20, len);
}

static void read_packet_skips_keepalive(void)
{
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        assert_case(0, "socketpair for keepalive read");
        return;
    }

    unsigned char stream[3 * SFT_HEADER_SIZE + 4];
    raw_header(stream, 0, 0, 0, 0);
    raw_header(stream + SFT_HEADER_SIZE, SFT_FLAG_INPUT, 0, 0, 0);
    raw_header(stream + 2 * SFT_HEADER_SIZE, SFT_FLAG_VIDEO | SFT_FLAG_KEY, 1280, 720, 4);
    memcpy(stream + 3 * SFT_HEADER_SIZE, "\0\0\0\1", 4);
    assert_case(write(fds[1], stream, sizeof(stream)) == (ssize_t)sizeof(stream),
                "write keepalive stream");

    atomic_bool running = true;
    sft_packet_header h;
    uint8_t payload[16];
    size_t size = 0;
    int rc = sft_read_packet(fds[0], &running, &h, payload, sizeof(payload), &size);
    assert_case(rc == 1 && sft_packet_is_video(&h) && size == 4,
                "read_packet skips keepalives and returns the next packet");

    close(fds[0]);
    close(fds[1]);
}


static unsigned int get32(const unsigned char *p)
{
    return (unsigned int)p[0] |
           ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) |
           ((unsigned int)p[3] << 24);
}

static unsigned long long get64(const unsigned char *p)
{
    unsigned long long value = 0;
    for (unsigned i = 0; i < 8; ++i)
        value |= (unsigned long long)p[i] << (8u * i);
    return value;
}

static void test_input_encoding(void)
{
    unsigned char message[SFT_INPUT_MESSAGE_SIZE];
    sft_encode_input_message(message, true, UINT64_MAX, -40000, 40000, -123, 456);

    assert_case(memcmp(message, "SFTI", 4) == 0, "SFTI magic");
    assert_case(get32(message + 4) == SFT_INPUT_PAD_ON, "SFTI connected flag");
    assert_case(get64(message + 8) == SFT_INPUT_BUTTON_MASK, "SFTI button mask");
    assert_case(get32(message + 16) == (unsigned int)(int)-32767, "SFTI left X clamp");
    assert_case(get32(message + 20) == 32767u, "SFTI left Y clamp");
    assert_case(get32(message + 24) == (unsigned int)(int)-123, "SFTI right X");
    assert_case(get32(message + 28) == 456u, "SFTI right Y");

    sft_encode_input_message(message, false, UINT64_MAX, 32767, 32767, 32767, 32767);
    assert_case(memcmp(message, "SFTI", 4) == 0, "SFTI release magic");
    assert_case(get32(message + 4) == 0u && get64(message + 8) == 0u,
                "SFTI release clears connection and buttons");
    assert_case(get32(message + 16) == 0u && get32(message + 20) == 0u &&
                get32(message + 24) == 0u && get32(message + 28) == 0u,
                "SFTI release clears sticks");
}

static void read_packet_returns_report(void)
{
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        assert_case(0, "socketpair for report read");
        return;
    }

    static const unsigned char body[] = "diagnostic";
    unsigned char stream[SFT_HEADER_SIZE + sizeof(body) - 1u];
    raw_header(stream, SFT_FLAG_AUDIO | SFT_FLAG_REPORT, 0, 1,
               (unsigned int)(sizeof(body) - 1u));
    memcpy(stream + SFT_HEADER_SIZE, body, sizeof(body) - 1u);
    assert_case(write(fds[1], stream, sizeof(stream)) == (ssize_t)sizeof(stream),
                "write diagnostic report packet");

    atomic_bool running = true;
    sft_packet_header header;
    uint8_t payload[64];
    size_t payload_size = 0;
    int rc = sft_read_packet(fds[0], &running, &header,
                             payload, sizeof(payload), &payload_size);
    assert_case(rc == 1 && sft_packet_is_report(&header) &&
                header.height == 1u && payload_size == sizeof(body) - 1u &&
                memcmp(payload, body, sizeof(body) - 1u) == 0,
                "read_packet returns the final diagnostic report chunk");

    close(fds[0]);
    close(fds[1]);
}

int main(void)
{
    test_input_encoding();
    sft_packet_header h;
    h = hdr(SFT_FLAG_VIDEO | SFT_FLAG_KEY, 1280, 720, 2000);
    assert_case(sft_validate_header(&h) == 0 && sft_packet_is_video(&h), "legacy IDR");

    h = hdr(SFT_FLAG_VIDEO | SFT_FLAG_KEY | SFT_FLAG_INPUT, 1280, 720, 2000);
    assert_case(h.raw_flags & SFT_FLAG_INPUT, "v0.7.20 capability remembered");
    assert_case(!(h.flags & SFT_FLAG_INPUT), "capability stripped from media flags");
    assert_case(sft_validate_header(&h) == 0, "v0.7.20 video supported");

    h = hdr(SFT_FLAG_AUDIO | SFT_FLAG_INPUT, 48000, 2, 4096);
    assert_case(sft_validate_header(&h) == 0 && sft_packet_is_audio(&h), "audio with informational INPUT");

    h = hdr(SFT_FLAG_AUDIO | SFT_FLAG_STATUS | SFT_FLAG_INPUT, 0, 0, 192);
    assert_case(sft_validate_header(&h) == 0 && sft_packet_is_status(&h), "status with INPUT");

    h = hdr(SFT_FLAG_VIDEO | SFT_FLAG_CROP | SFT_FLAG_CROP_MID, 1280, 720, 2000);
    assert_case(sft_validate_header(&h) == 0, "crop video accepted");

    h = hdr(SFT_FLAG_AUDIO | SFT_FLAG_CROP, 48000, 2, 4096);
    assert_case(sft_validate_header(&h) != 0, "crop audio rejected");

    h = hdr(0, 0, 0, 0);
    assert_case(sft_header_is_keepalive(&h), "empty keepalive header recognised");
    h = hdr(SFT_FLAG_INPUT, 0, 0, 0);
    assert_case(sft_header_is_keepalive(&h), "keepalive with INPUT recognised");
    h = hdr(SFT_FLAG_AUDIO, 48000, 2, 0);
    assert_case(!sft_header_is_keepalive(&h), "empty audio is not a keepalive");
    h = hdr(0, 0, 0, 16);
    assert_case(!sft_header_is_keepalive(&h), "flagless header with payload is not a keepalive");

    h = hdr(SFT_FLAG_AUDIO | SFT_FLAG_REPORT, 0, 0, 16384);
    assert_case(sft_packet_is_report(&h), "diagnostic report packet recognised");
    assert_case(!sft_packet_is_audio(&h), "report packet is not played as audio");
    assert_case(sft_validate_header(&h) == 0, "diagnostic report chunk accepted");

    h = hdr(SFT_FLAG_AUDIO | SFT_FLAG_REPORT, 0, 1, 16384);
    assert_case(sft_validate_header(&h) == 0, "final diagnostic report chunk accepted");

    h = hdr(SFT_FLAG_AUDIO | SFT_FLAG_REPORT, 48000, 2, 32);
    assert_case(sft_validate_header(&h) != 0, "report dimensions must be zero");
    h = hdr(SFT_FLAG_AUDIO | SFT_FLAG_REPORT, 0, 0, 16385);
    assert_case(sft_validate_header(&h) != 0, "report chunk size limit");

    h = hdr(SFT_FLAG_VIDEO | 0x200u, 1280, 720, 2000);
    assert_case(sft_validate_header(&h) != 0, "unknown future flag rejected");

    h = hdr(SFT_FLAG_VIDEO | SFT_FLAG_INPUT, 1920, 1080, 3000);
    assert_case(sft_validate_header(&h) == 0, "1080p video accepted");

    h = hdr(SFT_FLAG_VIDEO, 1920, 1200, 3000);
    assert_case(sft_validate_header(&h) != 0, "video dimension guard");

    read_packet_skips_keepalive();
    read_packet_returns_report();

    printf("SFTR v2 compatibility: %s\n", failures ? "FAILED" : "PASS");
    return failures ? 1 : 0;
}
