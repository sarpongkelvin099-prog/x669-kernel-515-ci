import sys
p = sys.argv[1] + "/bsp/modules/kernel5.15/audio/sprd/codec/sprd/sc2730/codec/sprd-codec.c"
s = open(p).read()
old = '''	ret = sprd_codec_read_efuse(pdev, "codec_product_info",
		&sprd_codec->codec_product_info);
	if (ret) {
		pr_err("%s:read codec_product_info failed!\\n", __func__);
		return ret;
	}
'''
new = '''	ret = sprd_codec_read_efuse(pdev, "codec_product_info",
		&sprd_codec->codec_product_info);
	if (ret) {
		/* stock 5.4 DT has no such efuse cell: default value, keep going */
		pr_warn("%s:read codec_product_info failed, using 0\\n", __func__);
		sprd_codec->codec_product_info = 0;
	}
'''
assert s.count(old) == 1
open(p, "w").write(s.replace(old, new))
print("codec: product_info efuse optional")
