import sys
p = sys.argv[1] + "/bsp/modules/kernel5.15/audio/sprd/codec/sprd/sc2730/codec/sprd-codec.c"
s = open(p).read()
old = "static struct snd_soc_component_driver soc_codec_dev_sprd_codec = {\n"
new = '''/*
 * Stock (5.4-era) DT addresses the codec DAIs as 0/2 = ap01 and 1 = ap23
 * (3 DAI slots).  The 5.15 driver only has 2 DAIs, so index 2 fails with
 * -EINVAL and the whole sound card never registers.  Map the indices.
 */
static int x669_codec_xlate_dai_name(struct snd_soc_component *c,
				     const struct of_phandle_args *args,
				     const char **dai_name)
{
	int id = args->args_count ? args->args[0] : 0;

	*dai_name = (id == 1) ? "sprd-codec-normal-ap23" :
			       "sprd-codec-normal-ap01";
	return 0;
}

static struct snd_soc_component_driver soc_codec_dev_sprd_codec = {
	.of_xlate_dai_name = x669_codec_xlate_dai_name,
'''
assert s.count(old) == 1
open(p, "w").write(s.replace(old, new))
print("codec: of_xlate_dai_name map 0/2->ap01 1->ap23")
