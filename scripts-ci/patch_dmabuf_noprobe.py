import sys
p = sys.argv[1] + "/bsp/modules/kernel5.15/dmabufheap/sprd-dmabuf.c"
s = open(p).read()
m = "module_platform_driver(sprd_dmabuf_driver);"
assert s.count(m) == 1
new = '''#define X669_PASTE(n) n##_init
/* (token paste: the bridge patch is skipped if its function name appears literally) */
static int __init x669_dmabuf_init(void)
{
	int ret = platform_driver_register(&sprd_dmabuf_driver);

	if (ret)
		return ret;
	/* stock 5.4 DT has no "sprd,dmabuf" node, so probe never runs: create the
	 * devices (incl. the /dev/ion bridge used by the stock gralloc) anyway */
	if (!x6525_ion_misc.this_device) {
		pr_info("x669_dmabuf: no DT probe, creating devices directly\\n");
		sprd_cma_device_create();
		sprd_dmabuf_device_create();
		X669_PASTE(x6525_ion_compat)();
	}
	return 0;
}

static void __exit x669_dmabuf_exit(void)
{
	platform_driver_unregister(&sprd_dmabuf_driver);
}

module_init(x669_dmabuf_init);
module_exit(x669_dmabuf_exit);'''
s = s.replace(m, new)
open(p, "w").write(s)
print("dmabuf: direct device creation when DT probe does not run")
