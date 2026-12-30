# **Porting IW3 maps**

Ideally, we would keep the Unlinker's output in the assets repository
and build the maps from it, as we do with the rest of our assets. We
can't quite do this yet since the Linker is unable to reproduce a
map's fastfile from its dump.

For the time being, we keep the Porter's output in
`zone_prebuilt/iw3/` (which is currently outside git) and have the
build system take care of its installation.

Note that the paths in this document, such as `zone_prebuilt/` and
`zone_raw/`, are in the IW4x assets repository (iw4x/assets), not in this
tree. `Maps.cpp` and `Compatibility/IW3/` are in iw4x-client.

## **Map names**

We insert `iw3_` into the names by which the maps are known to the
game. This allows us to have several versions of what is effectively
the same map (from IW3, IW4, CoD Online, etc.) without having to worry
about name clashes.

On disk we retain the original names. So, for example, for `mp_bloc`
we end up with the following:

```
zone_prebuilt/iw3/mp_bloc.ff         -> zone/iw3/mp_bloc.ff
zone_prebuilt/iw3/mp_bloc.iwd        -> main/iw3/mp_bloc.iwd
zone_prebuilt/iw3/mp_bloc_load.ff    -> zone/iw3/mp_bloc_load.ff
zone_prebuilt/iw3/mp_bloc_load.iwd   -> main/iw3/mp_bloc_load.iwd
```

Note that the zone in `mp_bloc.ff` is actually named `mp_iw3_bloc`.
See `Maps.cpp` in the client for how we arrange for this to work.

## **Converting a map**

For this we will need a reasonably recent build of OAT with the
Porter and Unlinker. To build the former:

```bash
make config=release_x64 PortingCli
```

Let's see what it takes to convert `mp_bloc`. Assuming `C4` and `G`
refer to our Call of Duty 4 and IW4x installations, respectively:

```bash
Porter --source-zone-dir "$C4/zone/english"                              \
       --source-zone mp_bloc                                             \
       --source-zone code_post_gfx_mp                                    \
       --source-zone common_mp                                           \
       --source-zone localized_common_mp                                 \
       --source-zone localized_code_post_gfx_mp                          \
       --source-iwd-dir "$C4/main"                                       \
       --stock-zone-dir "$G/zone/english"                                \
       --stock-zone ../iw3/common_mp                                     \
       --stock-zone patch_mp --stock-zone code_post_gfx                  \
       --stock-zone code_post_gfx_mp --stock-zone common_mp              \
       --stock-zone localized_common_mp                                  \
       --stock-zone localized_code_post_gfx_mp --stock-zone ui_mp        \
       --stock-zone ../iw4/patch_mp --stock-zone ../iw4/code_post_gfx_mp \
       --reference-zone mp_afghan --reference-zone mp_brecourt           \
       --reference-zone mp_rundown --reference-zone mp_subbase           \
       --reference-zone mp_terminal --reference-zone mp_underpass        \
       --reference-zone mp_estate --reference-zone mp_rust               \
       --technique-zone code_post_gfx --technique-zone common            \
       --technique-zone so_ghillies --technique-zone co_hunted           \
       --iw4x                                                            \
       --map mp_bloc=mp_iw3_bloc                                         \
       --name mp_iw3_bloc                                                \
       --output out/mp_bloc.ff
```

This is quite a command line, so let's go over the less obvious
parts.

The source zones are roughly what IW3 would load in the course of
starting `mp_bloc`. We need these since quite a few of the assets
referenced by the map are actually defined in one of the common
zones.

The stock zones describe a similar arrangement on the IW4 side.
The Porter can assume that anything found in these zones will be
available to the game by the time it loads our map. Note that
`../iw3/common_mp` is one of our own zones, so we will need to have
the IW3 support assets installed before doing the conversion.

There are quite a few assets in IW3 for which IW4 has a perfectly
good equivalent, except that it happens to reside in one of its
maps. This is what the reference zones are for. The Porter is free
to take assets from them, with the proviso that it has to include
these assets in the map it produces.

The technique zones serve much the same purpose for technique sets.
Somewhat conveniently, the IW4 singleplayer zones provide a good
deal of what we need here.

Finally, `--iw4x` tells the Porter that the resulting map will be
used with IW4x and that it can make use of our additions to the
engine (in particular, the IW3 compatibility support).

If all goes well, the Porter will report how many assets it has
written and we should now have the following:

```
out/
|-- mp_bloc.ff
`-- mp_iw3_bloc/
```

All that remains is to turn the contents of `mp_iw3_bloc/` into an
iwd:

```bash
cd out/mp_iw3_bloc
find . -type f | sed 's|^\./||' | LC_ALL=C sort | zip -q -0 -X -D ../mp_bloc.iwd -@
```

We sort the files here so that regenerating an iwd doesn't
needlessly change the order of its entries.

### **A couple of special cases**

It turns out that two of the maps refer to assets that we cannot
readily resolve from the IW3 installation. We deal with these by
giving the Porter a supplementary source zone.

The supplements can be found in `docs/porting/supplement/` in the
OAT tree (currently outside git).

For `mp_crash_snow`, add:

```bash
--source-zone iw3_supplement_crash_snow
```

The map refers to a sound called `emt_christmas_heli_radio` which,
despite its rather plausible name, we have been unable to find
anywhere in the game. For now we supply our own arrangement of a
public-domain Christmas carol.

`mp_shipment` needs a little more help:

```bash
--source-zone iw3_supplement_shipment  \
--borrow fx:fire/tire_fire_med@arcadia
```

Here we have a turret (`humvee_50cal_mp`) whose weapon definition
can be found in `main/iw_11.iwd` and whose sounds, somewhat
curiously, reside in the singleplayer `simplecredits` zone. The
supplement brings the two together.

We have a similar situation with `fire/tire_fire_med`, except
that there doesn't appear to be an IW3 zone containing the effect.
As luck would have it, IW4 has one in `arcadia`, so we use that.

Note that the supplementary zones are looked up in the source
zone directory. An easy way to arrange all this is to set up a
directory with symbolic links to the IW3 zones and put our
supplements there.

## **Converting the load zone**

There isn't much to a load zone for our purposes. We know the
materials that the game looks up by name and can ask the Porter
to convert these individually:

```bash
Porter --source-zone-dir "$C4/zone/english"                    \
       --source-zone mp_bloc_load                              \
       --source-zone code_post_gfx_mp --source-zone common_mp  \
       --source-iwd-dir "$C4/main"                             \
       --stock-zone-dir "$G/zone/english"                      \
       --stock-zone code_post_gfx_mp --stock-zone common_mp    \
       --stock-zone ui_mp                                      \
       --technique-zone code_post_gfx                          \
       --iw4x                                                  \
       --root 'material:$levelbriefing'                        \
       --root 'material:$victorybackdrop'                      \
       --root 'material:$defeatbackdrop'                       \
       --root rawfile:mp_bloc_load=mp_iw3_bloc_load            \
       --name mp_bloc_load                                     \
       --output out/mp_bloc_load.ff
```

The two images produced by this invocation go into
`mp_bloc_load.iwd`, which we make in much the same way as the map's
iwd.

@@ There is a slight complication here in that the above no longer
works with the current Porter. We now check whether an asset being
converted would replace one provided by a stock zone, which is
precisely what `$levelbriefing` does. In this case the replacement
is intentional and we will need to find a sensible way of expressing
this to the Porter, perhaps along the lines of what we already do
for impact tables. The load zones we currently ship were converted
on 2026-12-27, before we started performing this check.

## **Adding the map**

With the conversion out of the way, there are a few places where
we need to make the map known to the game.

Let's start by adding `iw3/mp_bloc` to the `maps` list in
`zone_prebuilt/buildfile`. The buildfile knows about the naming
convention and will pick up the other three files for us.

Next, we need an arena definition in
`zone_raw/iw3/patch_mp/iw3/basemaps.arena` with, among other things,
the following:

```
map          "mp_iw3_bloc"
environment  "iw3"
useteamzones "true"
mapimage     "preview_mp_iw3_bloc"
```

The `allieschar` and `axischar` fields should refer to the
corresponding IW3 team sets. The game will normally use whatever
teams the map script specifies, but we get a chance to override
them here.

One somewhat non-obvious detail is the `environment` field. If,
say, we specify `forest`, everything will appear to work fine
until someone with an unlocked ghillie suit joins the game.
At that point `_teams.gsc` will try to find the IW4 forest ghillie
model which, of course, we haven't loaded. The result is a sniper
with no body and a rather conspicuous pair of placeholder view
hands.

With `iw3`, we arrange for the script to use the sniper model
from the team set instead. And with `useteamzones`, we make sure
the game actually loads the zones providing these models.

The preview image and its material (`preview_mp_iw3_bloc`) go
into `zone_raw/iw3/patch_mp/` and are listed in
`zone_source/iw3/patch_mp.zone`.

We then add the map to the Modern Warfare Pack's list in
`Maps.cpp` and to `settings_bonus_modern_warfare_map.menu` in
`zone_raw/iw4/localized_ui_mp`.

## **Testing**

There is some rudimentary testing in `zone_prebuilt/` which can
be run with `b test`. At present, all we do there is read the
fastfiles back with the Unlinker and check that the zone names
are what we expect. This has proved useful for catching the
occasional misplaced fastfile.

When working on the Porter, it is often instructive to compare
the Unlinker's output before and after a change. For example,
if we have made a change to the conversion of impact tables,
we would ideally see just the corresponding changes in
`fx/iw_impacts.csv` and nothing else.

Much of the testing still has to happen in the game. It is
worth playing with several classes, particularly snipers, since
some missing assets are surprisingly easy to overlook during
ordinary testing.

If something doesn't look quite right, bear in mind that part
of the conversion happens at runtime in the client (see
`Compatibility/IW3/`). The `probeEncoding` console command is
often a good starting point for figuring out what is happening
with the world's shaders.
