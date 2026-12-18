#pragma once

#include "sft/protocol.h"

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sft_input {
    SDL_GameController *controller;
    bool initialized;
    bool sent_connected;
    uint64_t last_sent_us;
    uint8_t last_message[SFT_INPUT_MESSAGE_SIZE];
} sft_input;

bool sft_input_open(sft_input *input);

/*
 * Poll on the SDL/UI thread. Returns a full SFTI message when the console
 * advertises viewer input and the controller changed or its heartbeat is due.
 */
void sft_input_poll(
    sft_input *input,
    bool console_allows_input,
    uint64_t now_us,
    uint8_t out_message[SFT_INPUT_MESSAGE_SIZE],
    bool *out_send
);

void sft_input_close(sft_input *input);

#ifdef __cplusplus
}
#endif
