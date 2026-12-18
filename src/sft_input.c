#include "sft/input.h"
#include "sysdvr/log.h"

#include <string.h>

#define SFT_INPUT_HEARTBEAT_US 100000ULL
#define SFT_TRIGGER_THRESHOLD 16000

static void close_controller(sft_input *input)
{
    if (input->controller != NULL) {
        const char *name = SDL_GameControllerName(input->controller);
        LOGF("[sft-input] controller detached: %s\\n", name ? name : "unknown");
        SDL_GameControllerClose(input->controller);
        input->controller = NULL;
    }
}

static void discover_controller(sft_input *input)
{
    if (input->controller != NULL && !SDL_GameControllerGetAttached(input->controller))
        close_controller(input);

    if (input->controller != NULL) return;

    const int count = SDL_NumJoysticks();
    for (int i = 0; i < count; ++i) {
        if (!SDL_IsGameController(i)) continue;

        SDL_GameController *controller = SDL_GameControllerOpen(i);
        if (controller == NULL) {
            LOGF("[sft-input] could not open controller index=%d: %s\\n",
                 i, SDL_GetError());
            continue;
        }

        input->controller = controller;
        const char *name = SDL_GameControllerName(controller);
        LOGF("[sft-input] controller connected: %s\\n",
             name ? name : "unknown");
        break;
    }
}

static bool pressed(SDL_GameController *controller, SDL_GameControllerButton button)
{
    return SDL_GameControllerGetButton(controller, button) != 0;
}

static void set_button(uint64_t *buttons, unsigned bit, bool down)
{
    if (down) *buttons |= (uint64_t)1u << bit;
}

static void read_controller(
    SDL_GameController *controller,
    uint64_t *buttons,
    int32_t *left_x, int32_t *left_y,
    int32_t *right_x, int32_t *right_y)
{
    uint64_t value = 0;

    /* Switch buttons are mapped by physical position (South/East/North/West). */
    set_button(&value, 0, pressed(controller, SDL_CONTROLLER_BUTTON_B)); /* Switch A */
    set_button(&value, 1, pressed(controller, SDL_CONTROLLER_BUTTON_A)); /* Switch B */
    set_button(&value, 2, pressed(controller, SDL_CONTROLLER_BUTTON_Y)); /* Switch X */
    set_button(&value, 3, pressed(controller, SDL_CONTROLLER_BUTTON_X)); /* Switch Y */

    set_button(&value, 4, pressed(controller, SDL_CONTROLLER_BUTTON_LEFTSTICK));
    set_button(&value, 5, pressed(controller, SDL_CONTROLLER_BUTTON_RIGHTSTICK));
    set_button(&value, 6, pressed(controller, SDL_CONTROLLER_BUTTON_LEFTSHOULDER));
    set_button(&value, 7, pressed(controller, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
    set_button(&value, 8,
        SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > SFT_TRIGGER_THRESHOLD);
    set_button(&value, 9,
        SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > SFT_TRIGGER_THRESHOLD);

    set_button(&value, 10, pressed(controller, SDL_CONTROLLER_BUTTON_START)); /* + */
    set_button(&value, 11, pressed(controller, SDL_CONTROLLER_BUTTON_BACK));  /* - */
    set_button(&value, 12, pressed(controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT));
    set_button(&value, 13, pressed(controller, SDL_CONTROLLER_BUTTON_DPAD_UP));
    set_button(&value, 14, pressed(controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT));
    set_button(&value, 15, pressed(controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN));
    set_button(&value, 18, pressed(controller, SDL_CONTROLLER_BUTTON_GUIDE)); /* HOME */
    set_button(&value, 19, pressed(controller, SDL_CONTROLLER_BUTTON_MISC1)); /* Capture */

    *buttons = value;
    *left_x = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTX);
    *left_y = -(int32_t)SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_LEFTY);
    *right_x = SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_RIGHTX);
    *right_y = -(int32_t)SDL_GameControllerGetAxis(controller, SDL_CONTROLLER_AXIS_RIGHTY);
}

bool sft_input_open(sft_input *input)
{
    if (input == NULL) return false;
    memset(input, 0, sizeof(*input));

    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
        LOGF("[sft-input] SDL game-controller init failed: %s\\n", SDL_GetError());
        return false;
    }

    SDL_GameControllerEventState(SDL_ENABLE);
    input->initialized = true;
    discover_controller(input);
    return true;
}

void sft_input_poll(
    sft_input *input,
    bool console_allows_input,
    uint64_t now_us,
    uint8_t out_message[SFT_INPUT_MESSAGE_SIZE],
    bool *out_send)
{
    if (out_send != NULL) *out_send = false;
    if (input == NULL || !input->initialized ||
        out_message == NULL || out_send == NULL) return;

    SDL_GameControllerUpdate();
    discover_controller(input);

    if (!console_allows_input || input->controller == NULL) {
        if (input->sent_connected) {
            sft_encode_input_message(out_message, false, 0, 0, 0, 0, 0);
            memcpy(input->last_message, out_message, SFT_INPUT_MESSAGE_SIZE);
            input->last_sent_us = now_us;
            input->sent_connected = false;
            *out_send = true;
        }
        return;
    }

    uint64_t buttons = 0;
    int32_t left_x = 0, left_y = 0, right_x = 0, right_y = 0;
    read_controller(input->controller, &buttons,
                    &left_x, &left_y, &right_x, &right_y);

    sft_encode_input_message(out_message, true, buttons,
                             left_x, left_y, right_x, right_y);

    const bool changed = !input->sent_connected ||
        memcmp(input->last_message, out_message, SFT_INPUT_MESSAGE_SIZE) != 0;
    const bool heartbeat_due = now_us >= input->last_sent_us &&
        now_us - input->last_sent_us >= SFT_INPUT_HEARTBEAT_US;

    if (changed || heartbeat_due) {
        memcpy(input->last_message, out_message, SFT_INPUT_MESSAGE_SIZE);
        input->last_sent_us = now_us;
        input->sent_connected = true;
        *out_send = true;
    }
}

void sft_input_close(sft_input *input)
{
    if (input == NULL || !input->initialized) return;
    close_controller(input);
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    memset(input, 0, sizeof(*input));
}
