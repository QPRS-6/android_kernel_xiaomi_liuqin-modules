#include <linux/module.h>
#define INCLUDE_VERMAGIC
#include <linux/build-salt.h>
#include <linux/elfnote-lto.h>
#include <linux/export-internal.h>
#include <linux/vermagic.h>
#include <linux/compiler.h>

#ifdef CONFIG_UNWINDER_ORC
#include <asm/orc_header.h>
ORC_HEADER;
#endif

BUILD_SALT;
BUILD_LTO_INFO;

MODULE_INFO(vermagic, VERMAGIC_STRING);
MODULE_INFO(name, KBUILD_MODNAME);

__visible struct module __this_module
__section(".gnu.linkonce.this_module") = {
	.name = KBUILD_MODNAME,
	.init = init_module,
#ifdef CONFIG_MODULE_UNLOAD
	.exit = cleanup_module,
#endif
	.arch = MODULE_ARCH_INIT,
};

#ifdef CONFIG_RETPOLINE
MODULE_INFO(retpoline, "Y");
#endif

KSYMTAB_FUNC(mmrm_client_check_scaling_supported, "", "");
KSYMTAB_FUNC(mmrm_client_register, "", "");
KSYMTAB_FUNC(mmrm_client_deregister, "", "");
KSYMTAB_FUNC(mmrm_client_set_value, "", "");
KSYMTAB_FUNC(mmrm_client_set_value_in_range, "", "");
KSYMTAB_FUNC(mmrm_client_get_value, "", "");

SYMBOL_CRC(mmrm_client_check_scaling_supported, 0xde9150a8, "");
SYMBOL_CRC(mmrm_client_register, 0xb94b7c13, "");
SYMBOL_CRC(mmrm_client_deregister, 0x15e4a2d8, "");
SYMBOL_CRC(mmrm_client_set_value, 0x41cc8a8d, "");
SYMBOL_CRC(mmrm_client_set_value_in_range, 0xda28011b, "");
SYMBOL_CRC(mmrm_client_get_value, 0xb6f77941, "");

static const struct modversion_info ____versions[]
__used __section("__versions") = {
	{ 0x92997ed8, "_printk" },
	{ 0x279498f1, "__platform_driver_register" },
	{ 0xf5ab7c57, "platform_driver_unregister" },
	{ 0x80bc7084, "of_device_is_compatible" },
	{ 0x74661383, "kmalloc_caches" },
	{ 0xa8541c9b, "kmalloc_trace" },
	{ 0x37a0cba, "kfree" },
	{ 0x31b8c566, "sysfs_create_group" },
	{ 0x3ff466d3, "sysfs_remove_group" },
	{ 0x96848186, "scnprintf" },
	{ 0x3b6c41ea, "kstrtouint" },
	{ 0xf0fdf6cb, "__stack_chk_fail" },
	{ 0xf130037b, "of_match_node" },
	{ 0x8a964733, "of_find_property" },
	{ 0xe2d5255a, "strcmp" },
	{ 0xeb381163, "of_property_read_string_helper" },
	{ 0x9360f980, "devm_kmalloc" },
	{ 0x4d5ade10, "of_property_read_u32_index" },
	{ 0x9c81ceff, "simple_read_from_buffer" },
	{ 0x1f1faaa1, "debugfs_create_dir" },
	{ 0x44974417, "debugfs_create_file" },
	{ 0xe7916bec, "debugfs_create_u32" },
	{ 0xc0e26c03, "debugfs_create_u8" },
	{ 0x3ef04b32, "debugfs_remove" },
	{ 0x509826ca, "simple_open" },
	{ 0xeb233a45, "__kmalloc" },
	{ 0xa571f6b0, "__mutex_init" },
	{ 0x9a835040, "__list_del_entry_valid_or_report" },
	{ 0xd5977bfb, "mutex_lock" },
	{ 0xed55cabd, "mutex_unlock" },
	{ 0xa916b694, "strnlen" },
	{ 0x4829a47e, "memcpy" },
	{ 0x43f81957, "clk_round_rate" },
	{ 0x2e5a6763, "qcom_clk_get_voltage" },
	{ 0xcbd4898c, "fortify_panic" },
	{ 0x608741b5, "__init_swait_queue_head" },
	{ 0xb43f9365, "ktime_get" },
	{ 0x76d9b876, "clk_set_rate" },
	{ 0x7e19152a, "__list_add_valid_or_report" },
	{ 0x4e276f37, "module_layout" },
};

MODULE_INFO(depends, "clk-qcom");

MODULE_ALIAS("of:N*T*Cqcom,msm-mmrm");
MODULE_ALIAS("of:N*T*Cqcom,msm-mmrmC*");
