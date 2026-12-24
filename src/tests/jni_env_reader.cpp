#include "threading.hpp"

// Intentionally separate from the translation unit that calls attach_thread().
JNIEnv* read_test_jni_env() {
    return i2c::threading::env;
}
