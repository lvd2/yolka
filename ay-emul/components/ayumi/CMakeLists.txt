# ayumi by Peter Sovietov (MIT), vendored. See README.vendor.md.
idf_component_register(SRCS "ayumi.c"
                       INCLUDE_DIRS ".")

# Single-precision build for the ESP32 FPU (see the comment in ayumi.h).
# -fsingle-precision-constant makes literals such as the FIR coefficients
# float, so no expression is silently promoted to software double.
target_compile_definitions(${COMPONENT_LIB} PUBLIC AYUMI_USE_FLOAT)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -fsingle-precision-constant)
