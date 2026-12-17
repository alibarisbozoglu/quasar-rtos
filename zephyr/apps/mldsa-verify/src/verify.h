/* The ML-DSA side, apart from main.c because the reference headers define macros such as N, K, L and Q. */
#include <stdint.h>
#define VERIFY_SIG_MAX 4627                      /* ML-DSA-87 */
extern const unsigned int verify_alg, verify_sig_bytes, verify_package_bytes;
extern const char verify_name[];
const uint8_t *verify_package_sig(void);
/* verify of the package's manifest with the given signature: 0 = valid */
int verify_run(const uint8_t *sig);
