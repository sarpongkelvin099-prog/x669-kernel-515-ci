import sys
p = sys.argv[1] + "/bsp/modules/kernel5.15/display/dispc/sprd_dsi_panel.c"
s = open(p).read()

helper = r'''/*
 * Transsion stock DT uses its own property names for the panel:
 *   init-data (in lcm@0), sleep-in, sleep-out, power-on-sequence-kernel
 *   (triples: <id level delay>), power-off-sequence.  Same byte formats.
 */
static const void *x669_lcd_prop(struct device_node *n, const char *a,
				 const char *b, int *len)
{
	const void *v = of_get_property(n, a, len);
	struct device_node *c;

	if (v)
		return v;
	v = of_get_property(n, b, len);
	if (v)
		return v;
	c = of_get_child_by_name(n, "lcm@0");
	if (c) {
		v = of_get_property(c, b, len);
		of_node_put(c);
	}
	return v;
}

static int x669_seq(struct device_node *np, const char *name,
		    struct reset_sequence *out)
{
	int bytes, i, n;
	const __be32 *v = of_get_property(np, name, &bytes);
	u32 *q;

	out->items = 0;
	out->timing = NULL;
	if (!v)
		return -ENOENT;
	n = bytes / 12;
	q = kcalloc(n ? n : 1, 8, GFP_KERNEL);
	if (!q)
		return -ENOMEM;
	for (i = 0; i < n; i++) {
		q[2 * i] = be32_to_cpu(v[3 * i + 1]);
		q[2 * i + 1] = be32_to_cpu(v[3 * i + 2]);
	}
	out->items = n;
	out->timing = (struct gpio_timing *)q;
	return 0;
}

static int of_parse_reset_seq(struct device_node *np,
'''
old = "static int of_parse_reset_seq(struct device_node *np,\n"
assert s.count(old) == 1
s = s.replace(old, helper)

old = '''	struct property *prop;
	int bytes, rc;
	u32 *p;

	prop = of_find_property(np, "sprd,reset-on-sequence", &bytes);
'''
new = '''	struct property *prop;
	int bytes, rc;
	u32 *p;

	if (!of_find_property(np, "sprd,reset-on-sequence", NULL) &&
	    of_find_property(np, "power-on-sequence-kernel", NULL)) {
		rc = x669_seq(np, "power-on-sequence-kernel", &info->rst_on_seq);
		if (rc)
			return rc;
		x669_seq(np, "power-off-sequence", &info->rst_off_seq);
		x669_seq(np, "power-off-sequence", &info->rst_off_avdd_seq);
		pr_info("x669: panel reset seq from Transsion props on=%u off=%u\\n",
			info->rst_on_seq.items, info->rst_off_seq.items);
		return 0;
	}

	prop = of_find_property(np, "sprd,reset-on-sequence", &bytes);
'''
assert s.count(old) == 1
s = s.replace(old, new)

for a, b in (("sprd,initial-command", "init-data"),
             ("sprd,sleep-in-command", "sleep-in"),
             ("sprd,sleep-out-command", "sleep-out")):
    old = 'of_get_property(lcd_node, "%s", &bytes)' % a
    assert s.count(old) == 1, a
    s = s.replace(old, 'x669_lcd_prop(lcd_node, "%s", "%s", &bytes)' % (a, b))
open(p, "w").write(s)
print("panel: Transsion DT property fallbacks")
