#define _POSIX_C_SOURCE 200809L

#include "modem_tls.h"

#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>

#if MODEM_TLS_AVAILABLE
#if MBEDTLS_VERSION_MAJOR >= 3
#include "psa/crypto.h"
#endif
#if defined(ESP_PLATFORM)
#include "sdkconfig.h"
#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE)
#include "esp_crt_bundle.h"
#endif
#endif

static int tls_bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    int fd = *(const int *)ctx;
    int flags = 0;
#ifdef MSG_NOSIGNAL
    flags |= MSG_NOSIGNAL;
#endif
    ssize_t w = send(fd, buf, len, flags);
    if (w >= 0) {
        return (int)w;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    }
    return -1;
}

static int tls_bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    int fd = *(const int *)ctx;
    ssize_t r = recv(fd, buf, len, 0);
    if (r > 0) {
        return (int)r;
    }
    if (r == 0) {
        return 0;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        return MBEDTLS_ERR_SSL_WANT_READ;
    }
    return -1;
}
#endif /* MODEM_TLS_AVAILABLE */

void modem_tls_init(modem_tls_t *tls)
{
    if (!tls) {
        return;
    }
    memset(tls, 0, sizeof(*tls));
    tls->sock_fd = -1;
}

int modem_tls_start(modem_tls_t *tls,
                    int sock_fd,
                    const char *hostname,
                    bool verify_cert,
                    const char *custom_ca_pem)
{
    if (!tls || sock_fd < 0) {
        return -1;
    }
    if (tls->active) {
        modem_tls_close(tls);
    }

#if MODEM_TLS_AVAILABLE
#if MBEDTLS_VERSION_MAJOR >= 3
    (void)psa_crypto_init();
#endif
    mbedtls_ssl_init(&tls->ssl);
    mbedtls_ssl_config_init(&tls->conf);
    mbedtls_entropy_init(&tls->entropy);
    mbedtls_ctr_drbg_init(&tls->ctr_drbg);
    mbedtls_x509_crt_init(&tls->cacert);
    tls->active         = true;
    tls->handshake_done = false;
    tls->sock_fd        = sock_fd;

    static const unsigned char pers[] = "retromodem_tls";
    if (mbedtls_ctr_drbg_seed(&tls->ctr_drbg,
                              mbedtls_entropy_func,
                              &tls->entropy,
                              pers,
                              sizeof(pers) - 1) != 0 ||
        mbedtls_ssl_config_defaults(&tls->conf,
                                    MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
        modem_tls_close(tls);
        return -1;
    }

    mbedtls_ssl_conf_authmode(&tls->conf,
                              verify_cert ? MBEDTLS_SSL_VERIFY_REQUIRED : MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_rng(&tls->conf, mbedtls_ctr_drbg_random, &tls->ctr_drbg);

    if (custom_ca_pem && custom_ca_pem[0] != '\0') {
        if (mbedtls_x509_crt_parse(&tls->cacert,
                                   (const unsigned char *)custom_ca_pem,
                                   strlen(custom_ca_pem) + 1) != 0) {
            modem_tls_close(tls);
            return -1;
        }
        mbedtls_ssl_conf_ca_chain(&tls->conf, &tls->cacert, NULL);
    } else if (verify_cert) {
#if defined(ESP_PLATFORM) && defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE)
        if (esp_crt_bundle_attach(&tls->conf) != 0) {
            modem_tls_close(tls);
            return -1;
        }
#else
        /* Attach empty or system CA chain so MBEDTLS_SSL_VERIFY_REQUIRED enforces trust */
        mbedtls_ssl_conf_ca_chain(&tls->conf, &tls->cacert, NULL);
#endif
    }

    if (mbedtls_ssl_setup(&tls->ssl, &tls->conf) != 0) {
        modem_tls_close(tls);
        return -1;
    }
    if (hostname && hostname[0] != '\0') {
        if (mbedtls_ssl_set_hostname(&tls->ssl, hostname) != 0) {
            modem_tls_close(tls);
            return -1;
        }
    }

    mbedtls_ssl_set_bio(&tls->ssl, &tls->sock_fd, tls_bio_send, tls_bio_recv, NULL);
    if (modem_tls_step_handshake(tls) < 0) {
        modem_tls_close(tls);
        return -1;
    }
    return 0;
#else
    (void)hostname;
    (void)verify_cert;
    (void)custom_ca_pem;
    return -1;
#endif
}

int modem_tls_step_handshake(modem_tls_t *tls)
{
    if (!tls || !tls->active) {
        return -1;
    }
    if (tls->handshake_done) {
        return 1;
    }
#if MODEM_TLS_AVAILABLE
    int rc = mbedtls_ssl_handshake(&tls->ssl);
    if (rc == 0) {
        tls->handshake_done = true;
        return 1;
    }
    if (rc == MBEDTLS_ERR_SSL_WANT_READ ||
        rc == MBEDTLS_ERR_SSL_WANT_WRITE
#ifdef MBEDTLS_ERR_SSL_CRYPTO_IN_PROGRESS
        || rc == MBEDTLS_ERR_SSL_CRYPTO_IN_PROGRESS
#endif
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
        || rc == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
#endif
    ) {
        return 0;
    }
    return -1;
#else
    return -1;
#endif
}

ssize_t modem_tls_read(modem_tls_t *tls, uint8_t *buf, size_t max_len)
{
    if (!tls || !tls->active || !tls->handshake_done || !buf || max_len == 0) {
        return -2;
    }
#if MODEM_TLS_AVAILABLE
    int r;
    do {
        r = mbedtls_ssl_read(&tls->ssl, buf, max_len);
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
    } while (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET);
#else
    } while (0);
#endif

    if (r > 0) {
        return (ssize_t)r;
    }
    if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
        return 0;
    }
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
        errno = EAGAIN;
        return -1;
    }
    errno = ECONNRESET;
    return -2;
#else
    return -2;
#endif
}

ssize_t modem_tls_write(modem_tls_t *tls, const uint8_t *buf, size_t len)
{
    if (!tls || !tls->active || !tls->handshake_done || !buf) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }
#if MODEM_TLS_AVAILABLE
    size_t sent = 0;
    int retries = 64;
    while (sent < len && retries > 0) {
        int w = mbedtls_ssl_write(&tls->ssl, buf + sent, len - sent);
        if (w > 0) {
            sent += (size_t)w;
        } else if (w == MBEDTLS_ERR_SSL_WANT_WRITE ||
                   w == MBEDTLS_ERR_SSL_WANT_READ
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
                   || w == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
#endif
        ) {
            retries--;
        } else {
            return -1;
        }
    }
    return (sent > 0) ? (ssize_t)sent : -1;
#else
    return -1;
#endif
}

void modem_tls_close(modem_tls_t *tls)
{
    if (!tls || !tls->active) {
        return;
    }
#if MODEM_TLS_AVAILABLE
    if (tls->handshake_done && tls->sock_fd >= 0) {
        (void)mbedtls_ssl_close_notify(&tls->ssl);
    }
    mbedtls_ssl_free(&tls->ssl);
    mbedtls_ssl_config_free(&tls->conf);
    mbedtls_x509_crt_free(&tls->cacert);
    mbedtls_ctr_drbg_free(&tls->ctr_drbg);
    mbedtls_entropy_free(&tls->entropy);
#endif
    tls->active         = false;
    tls->handshake_done = false;
    tls->sock_fd        = -1;
}
