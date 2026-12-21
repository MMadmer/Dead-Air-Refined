return {
  voxels = {
    {
      name = "ground", pos = { 0, 0, 0 }, size = { 160, 160 }, voxel = 0.5, depth = 12, height = 24,
      materials = {
        { name = "litter", texture = "grnd\\grnd_leaves", material = "materials\\earth", tile = 4, under = "dirt", steep = "dirt" },
        { name = "dirt", texture = "grnd\\grnd_dirt_dark", material = "materials\\earth", tile = 4 },
        { name = "clearing", texture = "grnd\\grnd_dry_gr", material = "materials\\earth", tile = 4, under = "dirt", steep = "dirt", grass = true },
      },
      edits = {
        { op = "noise", amount = 1.6, scale = 22, seed = 7 },
        { op = "noise", amount = 0.35, scale = 5, seed = 11 },
        { op = "flatten", at = { 0.1, 0.8 }, radius = 7, falloff = 9, height = 0 },
        { op = "paint", at = { 0.1, 0.8 }, radius = 6, falloff = 3, material = "clearing" },
      },
    },
  },
}
