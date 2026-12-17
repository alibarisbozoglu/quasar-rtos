/* Reference ML-DSA verify (third_party/dilithium/ref), compiled into the image when the update agent does not already contain
 * it (MLDSA_VERIFY=lowmem). With the default, AGENT_MLDSA_REF, the app calls the agent's copy. */
#ifndef AGENT_MLDSA_REF
#include "sign.c"
#endif
