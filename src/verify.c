/* dewfog-verify: check Dewfog export files (.dewfog) by playing their games again.
 *
 *   dewfog-verify FILE...
 *
 * Prints one line of JSON per file, for example
 *   {"file":"a.dewfog","valid":true,"game_id":"9f3c...","rules":"1a2b3c4d","seed":123,
 *    "created":1763800000,"players":2,"seconds":1234.5,
 *    "molecules":{"Water":2,...},"atoms":{"H":4,...},"blocks":{"Ice block":3,...}}
 * or {"file":"b.dewfog","valid":false,"reason":"..."}.
 * Exit code 0 if every file is valid, 1 otherwise.
 *
 * For the website: count each game once, using `game_id`. The same game saved again
 * later (after more molecules) keeps the same id, so keep the upload that made most.
 * A game may take molecules left over from earlier games ("brought", by their game_id).
 * Check that no game's leftovers (brought + made - used) are taken more than once in
 * total, and that every game something was taken from is itself there and valid. */

#include "replay.h"

#include <stdio.h>

static void JsonString(const char *s)
{
    putchar('"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') printf("\\%c", c);
        else if (c < 0x20) printf("\\u%04x", c);
        else putchar(c);
    }
    putchar('"');
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s FILE...\n", argv[0]);
        return 2;
    }
    int bad = 0;
    for (int i = 1; i < argc; i++) {
        ReplayInfo r;
        bool ok = ReplayVerifyFile(argv[i], &r);
        printf("{\"file\":");
        JsonString(argv[i]);
        if (!ok) {
            printf(",\"valid\":false,\"reason\":");
            JsonString(r.reason);
            printf("}\n");
            bad++;
            continue;
        }
        printf(",\"valid\":true,\"game_id\":\"%016llx\",\"rules\":\"%08x\",\"seed\":%u,\"created\":%lld,"
               "\"players\":%d,\"seconds\":%.1f,\"molecules\":{",
               r.gameId, r.rules, r.seed, r.created, r.players, r.seconds);
        for (int m = 0; m < MOLECULE_COUNT; m++) {
            printf("%s", m ? "," : "");
            JsonString(MOLECULES[m].name);
            printf(":%d", r.molecules[m]);
        }
        printf("},\"atoms\":{");
        for (int e = 0; e < ELEMENT_COUNT; e++) {
            printf("%s", e ? "," : "");
            JsonString(ELEMENTS[e].symbol);
            printf(":%d", r.atoms[e]);
        }
        printf("},\"blocks\":{");   /* blocks still standing when saved */
        for (int b = 0; b < BLOCK_KINDS; b++) {
            printf("%s", b ? "," : "");
            JsonString(BLOCKS[b].name);
            printf(":%d", r.blocks[b]);
        }
        printf("},\"used\":{");   /* molecules turned into blocks */
        for (int m = 0; m < MOLECULE_COUNT; m++) {
            printf("%s", m ? "," : "");
            JsonString(MOLECULES[m].name);
            printf(":%d", r.used[m]);
        }
        printf("},\"brought\":[");   /* molecules taken from earlier games: each may be spent only once */
        for (int b = 0; b < r.broughtCount; b++) {
            printf("%s{\"game_id\":\"%016llx\",\"molecules\":{", b ? "," : "", r.brought[b].gameId);
            for (int m = 0; m < MOLECULE_COUNT; m++) {
                printf("%s", m ? "," : "");
                JsonString(MOLECULES[m].name);
                printf(":%d", r.brought[b].molecules[m]);
            }
            printf("}}");
        }
        printf("]}\n");
    }
    return bad ? 1 : 0;
}
