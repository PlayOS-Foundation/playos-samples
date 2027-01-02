/* SPDX-License-Identifier: MIT */
/*
 * PlayOS OSK demo — Sprint 17 T8.
 *
 * Proves a *game* can raise the system on-screen keyboard and receive text:
 *   tap the field (or press A) -> playos_input_request_text()
 *   the overlay renders the keyboard and owns the edit buffer
 *   playos_input_poll_text() delivers changed / committed / cancelled
 *
 * The keyboard is the same one the shell uses for the Wi-Fi passphrase, so this
 * is the "one system keyboard for shell and games" acceptance test. Text comes
 * from libplayos only; the game never draws a keyboard of its own.
 */
#include <playos/playos.h>
#include <playos/playos_input.h>

#include <raylib.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    InitWindow(1920, 1080, "PlayOS OSK Demo");
    SetTargetFPS(60);

    char text[PLAYOS_TEXT_MAX] = "";
    int  requested = 0;
    int  committed = 0;
    int  supported = playos_input_text_supported();

    printf("[oskdemo] window %dx%d, text entry %s\n",
           GetScreenWidth(), GetScreenHeight(),
           supported ? "available" : "UNAVAILABLE");
    fflush(stdout);

    while (!WindowShouldClose())
    {
        /* Drain keyboard results every frame. */
        PlayOSTextEvent ev;

        while (playos_input_poll_text(&ev))
        {
            if (ev.type == PLAYOS_TEXT_EVENT_CHANGED)
            {
                snprintf(text, sizeof(text), "%s", ev.text);
            }
            else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED)
            {
                snprintf(text, sizeof(text), "%s", ev.text);
                requested = 0;
                committed = 1;
                printf("[oskdemo] committed: \"%s\"\n", text);
                fflush(stdout);
            }
            else
            {
                requested = 0;
                printf("[oskdemo] cancelled\n");
                fflush(stdout);
            }
        }

        /* Raise the OSK: A on the controller, or a tap on the field. While a
         * request is in flight gameplay input is expected to pause — the OSK
         * owns the controller and the overlay is on top. */
        Rectangle field = { 260, 300, 1400, 140 };
        int tapped = 0;

        for (int i = 0; i < GetTouchPointCount(); i++)
        {
            Vector2 p = GetTouchPosition(i);
            if (CheckCollisionPointRec(p, field))
                tapped = 1;
        }

        if (!requested && supported &&
            (IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN) || tapped))
        {
            PlayOSTextRequest req;

            req.prompt  = "Type something";
            req.max_len = 63;
            req.masked  = 0;

            if (playos_input_request_text(&req) == 0)
            {
                requested = 1;
                committed = 0;
                text[0] = '\0';
                printf("[oskdemo] OSK requested\n");
                fflush(stdout);
            }
            else
            {
                printf("[oskdemo] request failed\n");
                fflush(stdout);
            }
        }

        BeginDrawing();
        ClearBackground((Color){ 16, 18, 28, 255 });

        DrawText("PlayOS OSK demo", 60, 60, 48, RAYWHITE);
        DrawText("Tap the field (or press A) to raise the system keyboard",
                 60, 130, 28, (Color){ 140, 150, 170, 255 });

        DrawRectangleRec(field, (Color){ 28, 34, 52, 255 });
        DrawRectangleLinesEx(field, 3,
                             requested ? (Color){ 250, 210, 74, 255 }
                                       : (Color){ 90, 100, 130, 255 });

        const char *shown = text[0] ? text
                          : (supported ? "Press A to type"
                                       : "on-screen keyboard unavailable");
        DrawText(shown, (int)field.x + 24, (int)field.y + 46, 48,
                 text[0] ? RAYWHITE : (Color){ 120, 130, 150, 255 });

        DrawText(committed ? "committed — A to type again"
                           : (requested ? "typing..." : "idle"),
                 60, 500, 28, (Color){ 120, 200, 140, 255 });

        EndDrawing();   /* always: the PlayOS raylib backend pumps input here */
    }

    CloseWindow();
    return 0;
}
