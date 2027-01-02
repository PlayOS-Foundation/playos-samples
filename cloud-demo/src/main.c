/* SPDX-License-Identifier: MIT */
/*
 * cloud-demo — Sprint 112/127 reference for playos_cloud.h.
 *
 * Local-first: every call records the game's saves/.playos/cloud state first and
 * returns offline JSON when unlinked/offline; the next online call syncs it.
 * Sprint 127 adds a versioned cloud save slot demo (upload/list/download/delete/sync).
 */
#include <playos/playos.h>

#include <stdio.h>
#include <stdlib.h>

static void show(const char *label, int rc, char *json)
{
    if (rc == 0 && json)
        printf("[cloud-demo] %s: %s\n", label, json);
    else
        printf("[cloud-demo] %s: rc=%d\n", label, rc);
    free(json);
}

int main(void)
{
    printf("[cloud-demo] supported=%d game=%s\n",
           playos_cloud_supported(),
           getenv("PLAYOS_GAME_ID") ? getenv("PLAYOS_GAME_ID") : "(unset)");

    char *out = NULL;
    size_t len = 0;
    int rc = playos_leaderboard_submit("high", 100.0, &out, &len);
    show("submit high 100", rc, out);

    out = NULL;
    rc = playos_leaderboard_submit("high", 40.0, &out, &len);
    show("submit high 40 (keeps best)", rc, out);

    out = NULL;
    rc = playos_leaderboard_submit("fast", 4200.0, &out, &len);
    show("submit fast 4200ms", rc, out);

    out = NULL;
    rc = playos_leaderboard_get("high", 10, 1, &out, &len);
    show("get high", rc, out);

    printf("[cloud-demo] progress score-100: %d\n",
           playos_achievement_progress("score-100", 100.0));
    printf("[cloud-demo] unlock first-run: %d\n",
           playos_achievement_unlock("first-run"));

    out = NULL;
    rc = playos_achievement_list(&out, &len);
    show("achievements", rc, out);

    /* Sprint 127: local-first versioned cloud save slot. */
    static const char save_payload[] = "demo-save-v1";
    out = NULL;
    rc = playos_cloud_save_upload("autosave", save_payload,
                                  sizeof(save_payload) - 1, &out, &len);
    show("save upload autosave", rc, out);

    out = NULL;
    rc = playos_cloud_save_list("auto", &out, &len);
    show("save list auto*", rc, out);

    out = NULL;
    rc = playos_cloud_save_download("autosave", &out, &len);
    show("save download autosave", rc, out);

    out = NULL;
    rc = playos_cloud_save_sync(&out, &len);
    show("save sync", rc, out);

    printf("[cloud-demo] save delete autosave: %d\n",
           playos_cloud_save_delete("autosave"));

    fflush(stdout);
    return 0;
}
