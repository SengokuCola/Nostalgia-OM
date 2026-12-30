#include <openssl/ssl.h>
#include <assert.h>
int ad_init_client_identity(SSL_CTX *);
int main(void) {
    SSL_CTX *a = SSL_CTX_new(TLS_client_method()), *b = SSL_CTX_new(TLS_client_method());
    assert(ad_init_client_identity(a) && ad_init_client_identity(b));
    X509 *x = SSL_CTX_get0_certificate(a);
    assert(X509_cmp(x, SSL_CTX_get0_certificate(b)) != 0);
    assert(X509_verify(x, SSL_CTX_get0_privatekey(a)) == 1);
    SSL_CTX_free(a);
    SSL_CTX_free(b);
    puts("Session identities OK");
    return 0;
}
