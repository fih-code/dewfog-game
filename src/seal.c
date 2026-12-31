/* The join code and encryption for online play.
 *
 * The host's game shows a random code, and the friends type it in. The code itself is
 * never sent. Instead:
 *   1. Each side makes up a secret number for this connection and sends a "half" made
 *      from it, together with a proof that only someone who knows the code can make.
 *   2. From its own secret, the other half and the code, each side works out the same
 *      two keys, one for each direction (X25519, then BLAKE2b).
 *   3. Every message after that is sealed (XChaCha20-Poly1305): nobody in between can
 *      read it, and a message that was changed, repeated or left out is noticed.
 * The secrets are forgotten afterwards, so someone who recorded a game can't read it
 * later, even with the code.
 *
 * All the real cryptography is Monocypher's (vendor/monocypher); this only puts it to use. */

#include "seal.h"
#include "monocypher.h"

#include <string.h>
#include <sys/random.h>

/* Letters only: in the game's font 8 and B, or 5 and S, look alike. And no vowels, so a
   random code never spells a word. */
static const char LETTERS[] = "BCDFGHJKLMNPQRSTVWXYZ";
#define LETTER_COUNT 21

static bool RandomBytes(unsigned char *out, int n)
{
    return getrandom(out, (size_t)n, 0) == n;   /* up to 256 bytes always come whole */
}

/* 16 letters to "BCDF-GHJK-LMNP-QRST" */
static void WithDashes(const char letters[CODE_LEN], char out[CODE_TEXT])
{
    int n = 0;
    for (int i = 0; i < CODE_LEN; i++) {
        if (i && i % 4 == 0) out[n++] = '-';
        out[n++] = letters[i];
    }
    out[n] = 0;
}

bool CodeNew(char out[CODE_TEXT])
{
    char letters[CODE_LEN];
    out[0] = 0;
    for (int n = 0; n < CODE_LEN; ) {
        unsigned char r;
        if (!RandomBytes(&r, 1)) return false;
        if (r < 12 * LETTER_COUNT) letters[n++] = LETTERS[r % LETTER_COUNT];   /* the few left over would favour some letters */
    }
    WithDashes(letters, out);
    return true;
}

bool CodeTidy(const char *typed, char out[CODE_TEXT])
{
    char letters[CODE_LEN];
    int n = 0;
    out[0] = 0;
    for (; *typed; typed++) {
        char c = *typed;
        if (c == '-' || c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (!strchr(LETTERS, c) || n == CODE_LEN) return false;
        letters[n++] = c;
    }
    if (n != CODE_LEN) return false;
    WithDashes(letters, out);
    return true;
}

void SealForget(void *data, int len) { crypto_wipe(data, (size_t)len); }

void SealCodeKey(const char *tidyCode, unsigned char out[SEAL_KEY])
{
    static const unsigned char NAME[] = "Dewfog join code 1";
    crypto_blake2b_keyed(out, SEAL_KEY, NAME, sizeof NAME - 1, (const unsigned char *)tidyCode, strlen(tidyCode));
}

bool HandshakeStart(Handshake *h, const unsigned char codeKey[SEAL_KEY])
{
    memcpy(h->code, codeKey, SEAL_KEY);
    if (!RandomBytes(h->secret, SEAL_KEY)) return false;
    crypto_x25519_public_key(h->mine, h->secret);
    return true;
}

/* The proof covers who is speaking, the game's version and everything sent so far. */
static void Proof(const unsigned char codeKey[SEAL_KEY], bool host, const unsigned char half[SEAL_KEY],
                  const Greeting *answered, unsigned version, unsigned char out[SEAL_KEY])
{
    unsigned char m[5 + SEAL_KEY + sizeof(Greeting)] = { 0 };
    m[0] = host ? 'H' : 'J';
    for (int i = 0; i < 4; i++) m[1 + i] = (unsigned char)(version >> (8 * i));
    memcpy(m + 5, half, SEAL_KEY);
    if (answered) memcpy(m + 5 + SEAL_KEY, answered, sizeof *answered);
    crypto_blake2b_keyed(out, SEAL_KEY, codeKey, SEAL_KEY, m, sizeof m);
}

void GreetingMake(const Handshake *h, bool host, const Greeting *theirs, unsigned version, Greeting *out)
{
    memcpy(out->half, h->mine, SEAL_KEY);
    Proof(h->code, host, h->mine, theirs, version, out->proof);
}

bool GreetingCheck(const unsigned char codeKey[SEAL_KEY], bool fromHost, const Greeting *ours, unsigned version, const Greeting *g)
{
    unsigned char want[SEAL_KEY];
    Proof(codeKey, fromHost, g->half, ours, version, want);
    bool ok = crypto_verify32(want, g->proof) == 0;
    crypto_wipe(want, sizeof want);
    return ok;
}

bool HandshakeFinish(Handshake *h, bool host, const Greeting *joiner, const Greeting *hostGreeting, SealKey *sending, SealKey *receiving)
{
    static const unsigned char ZERO[SEAL_KEY];
    unsigned char m[1 + SEAL_KEY + 2 * sizeof(Greeting)], keys[2 * SEAL_KEY];
    m[0] = 'K';
    crypto_x25519(m + 1, h->secret, host ? joiner->half : hostGreeting->half);
    bool ok = crypto_verify32(m + 1, ZERO) != 0;   /* a half made to give everyone the same answer */
    memcpy(m + 1 + SEAL_KEY, joiner, sizeof *joiner);
    memcpy(m + 1 + SEAL_KEY + sizeof *joiner, hostGreeting, sizeof *hostGreeting);
    crypto_blake2b_keyed(keys, sizeof keys, h->code, SEAL_KEY, m, sizeof m);
    memcpy(host ? receiving->key : sending->key, keys, SEAL_KEY);              /* joiner to host */
    memcpy(host ? sending->key : receiving->key, keys + SEAL_KEY, SEAL_KEY);   /* host to joiner */
    sending->count = receiving->count = 0;
    crypto_wipe(m, sizeof m);
    crypto_wipe(keys, sizeof keys);
    crypto_wipe(h, sizeof *h);
    return ok;
}

static void Nonce(SealKey *k, unsigned char out[24])
{
    memset(out, 0, 24);
    for (int i = 0; i < 8; i++) out[i] = (unsigned char)(k->count >> (8 * i));
    k->count++;   /* never the same twice with one key */
}

void Seal(SealKey *k, unsigned char *data, int len)
{
    unsigned char nonce[24];
    Nonce(k, nonce);
    crypto_aead_lock(data, data + len, k->key, nonce, NULL, 0, data, (size_t)len);
}

bool Unseal(SealKey *k, unsigned char *data, int len)
{
    unsigned char nonce[24];
    if (len < SEAL_EXTRA) return false;
    Nonce(k, nonce);
    len -= SEAL_EXTRA;
    return crypto_aead_unlock(data, data + len, k->key, nonce, NULL, 0, data, (size_t)len) == 0;
}
