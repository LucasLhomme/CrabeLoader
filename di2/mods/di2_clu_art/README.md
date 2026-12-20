# CLU DI2 clean artwork — 0.2.1

Requires DI2 CrabeLoader v0.25 or later with engine asset VFS and di2_clu.
The large 512x512 figure and small 256x256 carousel image use the approved
generated clean artwork, without TEMP lettering. Original HUD and skill portrait assets are retained. The old selection ring is
replaced by a matching cyan/white figure outline derived from the clean figure alpha. Textures load loose from this mod folder;
no original archives are modified. Restart after updating assets.

The generated artwork reconstructs the boots/base and changes some source detail.
Its full-resolution PNG is provided separately in the package artwork folder.
DDS files use native-supported BGRA32 with alpha to retain clean edges.

Native My Collection routing for CLU is still under investigation. Installing
artwork does not itself fix which image that screen requests. Verify descriptor
and texture served messages in di2-probe.log when checking a screen.

Selection outline validation: 512x512, transparent interior, native TEXB reference,
DDS pixel/alpha round trip, and all five UI asset references decoded successfully.
Restart after installing so the old ring is not served from the game cache.
