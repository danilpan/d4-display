// Хост-тест криптографии канала узел <-> дисплей (main/link_crypto.c).
//   cc -I../main -I/opt/homebrew/opt/mbedtls/include tools/test_link_crypto.c main/link_crypto.c \
//      -L/opt/homebrew/opt/mbedtls/lib -lmbedcrypto -o /tmp/lc_test && /tmp/lc_test
#include <stdio.h>
#include <string.h>
#include "link_crypto.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void) {
    const uint8_t key[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    const uint8_t sess[8] = {0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8};
    const uint8_t mac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
    const uint8_t mac2[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x61};
    CHECK(lc_init(key));

    uint8_t hello[LC_HELLO_LEN];
    CHECK(lc_hello_make(sess, mac, hello));
    CHECK(lc_hello_verify(hello, sizeof(hello), mac));
    CHECK(!lc_hello_verify(hello, sizeof(hello), mac2));     // чужой MAC
    uint8_t bad[LC_HELLO_LEN];
    memcpy(bad, hello, sizeof(bad)); bad[3] ^= 1;
    CHECK(!lc_hello_verify(bad, sizeof(bad), mac));          // подменена сессия
    memcpy(bad, hello, sizeof(bad)); bad[LC_HELLO_LEN - 1] ^= 1;
    CHECK(!lc_hello_verify(bad, sizeof(bad), mac));          // испорчен тег

    uint8_t msg[40];
    for (int i = 0; i < 40; i++) msg[i] = (uint8_t)(i * 7);
    uint8_t frame[LC_DATA_HDR + 220 + LC_TAG_LEN];
    size_t n = lc_data_seal(sess, 5, msg, sizeof(msg), frame, sizeof(frame));
    CHECK(n == LC_DATA_HDR + sizeof(msg) + LC_TAG_LEN);
    CHECK(memcmp(frame + LC_DATA_HDR, msg, sizeof(msg)) != 0); // действительно зашифровано
    uint8_t out[220];
    CHECK(lc_data_open(frame, n, out, sizeof(out)) == (int)sizeof(msg));
    CHECK(memcmp(out, msg, sizeof(msg)) == 0);

    uint8_t s2[8]; uint32_t c2;
    CHECK(lc_data_header(frame, n, s2, &c2) && c2 == 5 && memcmp(s2, sess, 8) == 0);

    uint8_t t[sizeof(frame)];
    memcpy(t, frame, n); t[LC_DATA_HDR + 3] ^= 0x40;
    CHECK(lc_data_open(t, n, out, sizeof(out)) < 0);          // испорчен шифртекст
    memcpy(t, frame, n); t[9] ^= 1;
    CHECK(lc_data_open(t, n, out, sizeof(out)) < 0);          // подменён счётчик
    memcpy(t, frame, n); t[2] ^= 1;
    CHECK(lc_data_open(t, n, out, sizeof(out)) < 0);          // подменена сессия
    CHECK(lc_data_open(frame, n - 1, out, sizeof(out)) < 0);  // обрезан

    uint8_t frame2[sizeof(frame)];
    size_t n2 = lc_data_seal(sess, 6, msg, sizeof(msg), frame2, sizeof(frame2));
    CHECK(n2 == n && memcmp(frame, frame2, n) != 0);          // разный счётчик - разный шифртекст

    CHECK(lc_data_seal(sess, 0, msg, 1, frame, sizeof(frame)) == 0);          // ctr=0 запрещён
    CHECK(lc_data_seal(sess, 0xFFFFFFFFu, msg, 1, frame, sizeof(frame)) == 0); // зарезервирован под HELLO
    CHECK(lc_data_seal(sess, 1, msg, sizeof(msg), frame, 10) == 0);            // мал буфер

    // Максимальное сообщение влезает в ESP-NOW (250 байт).
    uint8_t big[220] = {0};
    size_t nb = lc_data_seal(sess, 7, big, sizeof(big), frame, sizeof(frame));
    CHECK(nb == LC_DATA_HDR + 220 + LC_TAG_LEN && nb <= 250);
    CHECK(lc_data_open(frame, nb, out, sizeof(out)) == 220);

    // Другой ключ - ничего не открывается.
    const uint8_t key2[16] = {9};
    CHECK(lc_init(key2));
    CHECK(lc_data_open(frame, nb, out, sizeof(out)) < 0);
    CHECK(!lc_hello_verify(hello, sizeof(hello), mac));

    printf(fails ? "FAILED: %d\n" : "OK: all link crypto checks passed\n", fails);
    return fails != 0;
}
