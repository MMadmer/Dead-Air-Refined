return {
  models = {
    { name = "stalker", visual = "actors\\stalker_neutral\\stalker_neutral_nauchniy", pos = { -0.32419562, -0.184, -0.3535355 }, rot = { 0, -40, 0 }, cycle = "animpoint_sit_normal_guitar_idle_1" },
    { name = "guitar", visual = "dynamics\\devices\\dev_guitar\\dev_guitar", pos = { -0.3041956, 0.71, -0.02353552 }, rot = { 9.5817155, 23.518104, 72.58594 }, parent = "stalker", bone = "bip01_l_hand" },
    { name = "seat", visual = "models/camp/equipment_trees_log_01.meshasset", pos = { -0.44919562, 0.023, -0.5025355 }, rot = { 0, -40, 0 }, scale = { 0.38, 0.38, 0.38 } },
  },
  cameras = {
    { name = "by_the_fire", pos = { -0.55, 1.1, -4 }, rot = { -2.5, 0, 0 }, fov = 38 },
  },
}
