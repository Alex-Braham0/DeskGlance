// Read by mbedTLS after its own settings (see CMakeLists.txt). Home Wi-Fi uses little of it.
#undef MBEDTLS_ARIA_C              // a cipher nothing here uses
#define MBEDTLS_AES_FEWER_TABLES   // 6 KB smaller. Slower, but it only runs while joining: the Wi-Fi hardware does the rest
