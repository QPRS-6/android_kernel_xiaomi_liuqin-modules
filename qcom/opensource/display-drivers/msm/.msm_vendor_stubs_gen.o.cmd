savedcmd_/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/msm_vendor_stubs_gen.o := clang -Wp,-MMD,/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/.msm_vendor_stubs_gen.o.d -nostdinc -I../arch/arm64/include -I./arch/arm64/include/generated -I../include -I./include -I../arch/arm64/include/uapi -I./arch/arm64/include/generated/uapi -I../include/uapi -I./include/generated/uapi -include ../include/linux/compiler-version.h -include ../include/linux/kconfig.h -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/include/uapi/display -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/include -include ../include/linux/compiler_types.h -D__KERNEL__ --target=aarch64-linux-gnu -fintegrated-as -Werror=unknown-warning-option -Werror=ignored-optimization-argument -Werror=option-ignored -Werror=unused-command-line-argument -mlittle-endian -DKASAN_SHADOW_SCALE_SHIFT= -fmacro-prefix-map=../= -Werror -DANI_LITTLE_BYTE_ENDIAN -DANI_LITTLE_BIT_ENDIAN -DDOT11F_LITTLE_ENDIAN_HOST -DANI_COMPILER_TYPE_GCC -DANI_OS_TYPE_ANDROID=6 -DPTT_SOCK_SVC_ENABLE -Wall -Werror -D__linux__ -DMULTI_IF_NAME=\"\" -std=gnu11 -fshort-wchar -funsigned-char -fno-common -fno-PIE -fno-strict-aliasing -mgeneral-regs-only -DCONFIG_CC_HAS_K_CONSTRAINT=1 -Wno-psabi -fasynchronous-unwind-tables -mbranch-protection=pac-ret -Wa,-march=armv8.5-a -DARM64_ASM_ARCH='"armv8.5-a"' -ffixed-x18 -DKASAN_SHADOW_SCALE_SHIFT= -fno-delete-null-pointer-checks -O2 -fstack-protector-strong -fno-omit-frame-pointer -fno-optimize-sibling-calls -ftrivial-auto-var-init=zero -fsanitize=kcfi -falign-functions=4 -fstrict-flex-arrays=3 -fno-strict-overflow -fno-stack-check -fno-builtin-wcslen -Wall -Wundef -Werror=implicit-function-declaration -Werror=implicit-int -Werror=return-type -Werror=strict-prototypes -Wno-format-security -Wno-trigraphs -Wno-frame-address -Wno-address-of-packed-member -Wframe-larger-than=2048 -Wno-gnu -Wno-unused-but-set-variable -Wno-unused-const-variable -Wvla -Wno-pointer-sign -Wcast-function-type -Wimplicit-fallthrough -Werror=date-time -Werror=incompatible-pointer-types -Wenum-conversion -Wno-unused-but-set-variable -Wno-unused-const-variable -Wno-pointer-to-enum-cast -Wno-tautological-constant-out-of-range-compare -Wno-unaligned-access -Wno-cast-function-type-strict -Wno-enum-compare-conditional -Wno-missing-field-initializers -Wno-type-limits -Wno-shift-negative-value -Wno-enum-enum-conversion -Wno-initializer-overrides -Wno-sign-compare -g -gdwarf-5 -gz=zstd -Wno-error -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/drivers/clk/qcom -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/include/linux -mstack-protector-guard=sysreg -mstack-protector-guard-reg=sp_el0 -mstack-protector-guard-offset=1568 -include /home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/config/gki_waipiodispconf.h -Iinclude/linux -Iinclude/linux/drm -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/include -I/drivers/clk/qcom -I/drivers/clk/qcom -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/include/linux -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/rotator -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/dp -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/dsi -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/sde -I/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/include/uapi/display -Wheader-guard  -fsanitize=array-bounds -fsanitize=local-bounds -fsanitize-undefined-trap-on-error  -DMODULE  -DKBUILD_BASENAME='"msm_vendor_stubs_gen"' -DKBUILD_MODNAME='"msm_drm"' -D__KBUILD_MODNAME=kmod_msm_drm -c -o /home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/msm_vendor_stubs_gen.o /home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/msm_vendor_stubs_gen.c  

source_/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/msm_vendor_stubs_gen.o := /home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/msm_vendor_stubs_gen.c

deps_/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/msm_vendor_stubs_gen.o := \
  ../include/linux/compiler-version.h \
    $(wildcard include/config/CC_VERSION_TEXT) \
  ../include/linux/kconfig.h \
    $(wildcard include/config/CPU_BIG_ENDIAN) \
    $(wildcard include/config/BOOGER) \
    $(wildcard include/config/FOO) \
  ../include/linux/compiler_types.h \
    $(wildcard include/config/DEBUG_INFO_BTF) \
    $(wildcard include/config/PAHOLE_HAS_BTF_TAG) \
    $(wildcard include/config/FUNCTION_ALIGNMENT) \
    $(wildcard include/config/CC_IS_GCC) \
    $(wildcard include/config/X86_64) \
    $(wildcard include/config/ARM64) \
    $(wildcard include/config/HAVE_ARCH_COMPILER_H) \
    $(wildcard include/config/CC_HAS_COUNTED_BY) \
    $(wildcard include/config/CC_HAS_ASM_INLINE) \
  ../include/linux/compiler_attributes.h \
  ../include/linux/compiler-clang.h \
    $(wildcard include/config/ARCH_USE_BUILTIN_BSWAP) \
    $(wildcard include/config/CLANG_VERSION) \
  ../arch/arm64/include/asm/compiler.h \
    $(wildcard include/config/ARM64_PTR_AUTH_KERNEL) \
    $(wildcard include/config/ARM64_PTR_AUTH) \
    $(wildcard include/config/BUILTIN_RETURN_ADDRESS_STRIPS_PAC) \
  /home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/config/gki_waipiodispconf.h \
    $(wildcard include/config/DRM_MSM) \
    $(wildcard include/config/DRM_MSM_SDE) \
    $(wildcard include/config/SYNC_FILE) \
    $(wildcard include/config/DRM_MSM_DSI) \
    $(wildcard include/config/DRM_MSM_DP) \
    $(wildcard include/config/DRM_MSM_DP_MST) \
    $(wildcard include/config/DSI_PARSER) \
    $(wildcard include/config/DRM_SDE_WB) \
    $(wildcard include/config/DRM_SDE_RSC) \
    $(wildcard include/config/DRM_MSM_REGISTER_LOGGING) \
    $(wildcard include/config/MSM_MMRM) \
    $(wildcard include/config/DRM_SDE_EVTLOG_DEBUG) \
    $(wildcard include/config/QCOM_MDSS_PLL) \
    $(wildcard include/config/GKI_DISPLAY) \
    $(wildcard include/config/MSM_EXT_DISPLAY) \
    $(wildcard include/config/DRM_SDE_VM) \
    $(wildcard include/config/HDCP_QSEECOM) \

/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/msm_vendor_stubs_gen.o: $(deps_/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/msm_vendor_stubs_gen.o)

$(deps_/home/zrx/文档/kernel/android_kernel_xiaomi_liuqin-6.6/../android_kernel_xiaomi_sm8450-modules-6.6/qcom/opensource/display-drivers/msm/msm_vendor_stubs_gen.o):
