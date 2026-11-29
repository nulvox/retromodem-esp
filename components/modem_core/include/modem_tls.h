#ifndef MODEM_TLS_H
#define MODEM_TLS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#if defined(ESP_PLATFORM) || defined(HAVE_MBEDTLS)
#define MODEM_TLS_AVAILABLE 1
#include "mbedtls/version.h"
#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_crt.h"
#else
#define MODEM_TLS_AVAILABLE 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool                     active;
    bool                     handshake_done;
    int                      sock_fd;
#if MODEM_TLS_AVAILABLE
    mbedtls_ssl_context      ssl;
    mbedtls_ssl_config       conf;
    mbedtls_entropy_context  entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_x509_crt         cacert;
#endif
} modem_tls_t;

void    modem_tls_init(modem_tls_t *tls);
int     modem_tls_start(modem_tls_t *tls,
                        int sock_fd,
                        const char *hostname,
                        bool verify_cert,
                        const char *custom_ca_pem);
/* Returns: 1 = handshake complete, 0 = in progress (WANT_READ/WANT_WRITE), -1 = error */
int     modem_tls_step_handshake(modem_tls_t *tls);
/* Returns: >0 bytes read, 0 on clean EOF/close_notify, -1 with errno=EAGAIN on WANT_READ, -2 on fatal error */
ssize_t modem_tls_read(modem_tls_t *tls, uint8_t *buf, size_t max_len);
/* Returns: >=0 bytes written, -1 on error */
ssize_t modem_tls_write(modem_tls_t *tls, const uint8_t *buf, size_t len);
void    modem_tls_close(modem_tls_t *tls);

#ifdef __cplusplus
}
#endif

#endif /* MODEM_TLS_H */
