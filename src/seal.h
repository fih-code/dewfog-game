#ifndef SEAL_H
#define SEAL_H

/* The join code, and the encryption that comes from it (see seal.c). */

#include <stdbool.h>

#define CODE_LEN  16             /* letters in a join code: about 70 random bits, far too many to guess */
#define CODE_TEXT (CODE_LEN + 4) /* room for it as text, "BCDF-GHJK-LMNP-QRST" */

/* Make a new random code. False if this computer can't give us safe random numbers. */
bool CodeNew(char out[CODE_TEXT]);
/* Tidy a code someone typed (small letters and spaces are fine).
   False if it isn't a whole code. */
bool CodeTidy(const char *typed, char out[CODE_TEXT]);

#define SEAL_KEY   32
#define SEAL_EXTRA 16   /* bytes a sealed message is longer than what's in it */

/* One direction of a connection. */
typedef struct {
    unsigned char key[SEAL_KEY];
    unsigned long long count;   /* messages so far: each is sealed differently, and must arrive in order */
} SealKey;

/* What each side needs to agree on the keys. */
typedef struct {
    unsigned char code[SEAL_KEY];     /* made from the join code */
    unsigned char secret[SEAL_KEY];   /* made up for this connection only, never sent */
    unsigned char mine[SEAL_KEY];     /* what we send of it */
} Handshake;

/* A greeting: the sender's half of the keys, and proof that it knows the code. */
typedef struct { unsigned char half[SEAL_KEY], proof[SEAL_KEY]; } Greeting;

void SealCodeKey(const char *tidyCode, unsigned char out[SEAL_KEY]);
bool HandshakeStart(Handshake *h, const unsigned char codeKey[SEAL_KEY]);
/* The joining side greets first; the host's greeting answers that exact one (`theirs`). */
void GreetingMake(const Handshake *h, bool host, const Greeting *theirs, unsigned version, Greeting *out);
bool GreetingCheck(const unsigned char codeKey[SEAL_KEY], bool fromHost, const Greeting *ours, unsigned version, const Greeting *g);
/* Both sides now work out the same two keys. Forgets the secret. False if the other half is no good. */
bool HandshakeFinish(Handshake *h, bool host, const Greeting *joiner, const Greeting *hostGreeting, SealKey *sending, SealKey *receiving);

/* Seal `len` bytes in place; the 16 extra bytes go right after them. */
void Seal(SealKey *k, unsigned char *data, int len);
/* Open `len` sealed bytes in place. False if anything was changed, left out, repeated or reordered. */
bool Unseal(SealKey *k, unsigned char *data, int len);
void SealForget(void *data, int len);   /* wipe a secret from memory */

#endif
