# cubiomes

Works out which biomes and structures Minecraft makes from a seed. From https://github.com/xpple/cubiomes at
beb97a3ccd6e88dfaffd1362b681975eec0dc7cd, a fork of https://github.com/Cubitect/cubiomes. MIT, see LICENSE.

Only what the map of a world needs is here. Left out: loot tables, ores, carvers, villages before 1.14, the seed search
on disk, the sine table, and everything in util.c that reads or writes files or colours.

Changed so that MSVC builds it:

- arrays with a length only known at run time have a fixed one (finders.c, features/abandoned_camp.c) or are counted by
  hand (terrainnoise.c)
- the list of shipwrecks has no compound literals (finders.c)
- __builtin_popcountll is written out (rng.h)

To update, take the same files and make the same changes. SeedMap_test has seeds whose answers are known.
