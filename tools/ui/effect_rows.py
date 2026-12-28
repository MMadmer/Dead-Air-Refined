# What a medicine or a meal does, a row for each: its name in the configs, the sign, how many times larger the number of the
# configs is shown and in what units. The rows of the card of a thing and of the list of what works now beside the inventory.
EFFECT = (
    ('boost_health_restore', 'plus', 60000, 'st_perc_min', {}),
    ('boost_power_restore', 'runner', 100000, 'st_microg', {}),
    ('boost_radiation_restore', 'dose_out', 6000000, 'st_msv_sec', {}),
    ('boost_bleeding_restore', 'healed_drop', 150000, 'st_ml_min', dict(show_sign=0)),
    ('boost_max_weight', 'arm', 1, 'st_kg', {}),
    ('boost_radiation_protection', 'trefoil', 12000, 'st_msv', {}),
    ('boost_telepat_protection', 'head', 100, 'st_mt', {}),
    ('boost_chemburn_protection', 'biohazard', 100, 'st_perc', {}),
    ('boost_burn_immunity', 'flame', 300, 'st_kw_m2', {}),
    ('boost_shock_immunity', 'bolt', 480, 'st_v', {}),
    ('boost_radiation_immunity', 'trefoil', 3000, 'st_msv', {}),
    ('boost_telepat_immunity', 'head', 300, 'st_mt', {}),
    ('boost_chemburn_immunity', 'biohazard', 380000, 'st_perc', {}),
    ('boost_satiety', 'cutlery', 1000, 'st_item_kcal', {}),
    ('boost_bleeding', 'drop', 1250, 'st_ml_min', dict(show_sign=0)),
    ('boost_radiation', 'trefoil', 10000, 'st_msv', {}),
    ('boost_anabiotic', 'moon', None, None, {}),
    ('boost_time', 'clock', 1, 'st_cmp_unit_sec', dict(show_sign=0)),
)
