# Offline Japanese bitmap inputs

`sources/` contains the required upstream bitmap inputs compressed with
deterministic gzip (`mtime=0`). The generator reads these files directly and
does not run a configure script or access the network.

The M+ inputs are from PixelMplus commit
`d89b95f04eeb95bf98bb09cb9234a2f99d186df5`; `LICENSE_E` and `LICENSE_J` are
kept beside the inputs. The 12, 14, and 16 pixel Shinonome inputs are from
commit `053b21e0a11ef5799c1ea3cefc374763add80617`; its `LICENSE` is included.
`sources/README.md` records the vendored input scope.

Generate a build pack with:

```sh
python3 tools/japanese_font_generator.py --output-dir build/japanese-fonts \
  --profile standard --set jis0208
```

The generator validates BDF `ENCODING`, `BBX`, `DWIDTH`, ascent/descent, and
row padding. Unsupported requested code points are errors. Generated C data
belongs under the build directory and is intentionally not tracked here.
