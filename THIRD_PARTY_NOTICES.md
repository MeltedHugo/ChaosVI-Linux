# Third-party notices

Chaos VI is MIT licensed (see [LICENSE](LICENSE)). It includes or is derived from the following.

## Kerosene (MIT)

Parts of Chaos VI's code (how natives are called for spawning, clothing, weapons, vehicle parts, body shape and more,
noted beside the code) are adapted from Kerosene. The
generated tables in `ChaosVI/` (`outfit_items.inc`, `vehicles_all.inc`, `peds_all.inc`, `weapons_all.inc`,
`vehicle_slots.inc`, `whoami_models.inc`, `animals_play.inc`) are generated from Kerosene's data files (the outfit,
vehicle part and native tables by the scripts in `ChaosVI/tools`).

```
MIT License

Copyright (c) 2026 ACDevkit and the Kerosene contributors (https://github.com/ACDevkit/Kerosene, https://kerosene.gg)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## ViceHook SDK (MIT)

`sdk/vicehook` is ViceHook's plugin SDK, included unchanged. Its own notice is
[`sdk/vicehook/NOTICE.md`](sdk/vicehook/NOTICE.md): `natives.h` is adapted from the GTA VI NativeDB of
ScriptHook VI, licensed CC BY 4.0.

```
MIT License

Copyright (c) 2026 Ethan Aldrich

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

The MIT License covers ViceHook's own code. data/ and the generated
sdk/inc/natives.h are under CC BY 4.0: see NOTICE.md.
```

## Lua 5.4.7 (MIT)

`lua/` is Lua 5.4.7 from lua.org, unchanged.

```
Copyright (C) 1994-2024 Lua.org, PUC-Rio.

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## miniaudio 0.11.26 (public domain or MIT No Attribution)

`audio-lib/miniaudio.h` is miniaudio by David Reid (https://github.com/mackron/miniaudio), unchanged. It plays the
activation sounds. It's offered as public domain or under MIT No Attribution; Chaos VI uses it under the latter:

```
ALTERNATIVE 2 - MIT No Attribution
===============================================================================
Copyright 2026 David Reid

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## stb_vorbis 1.25 (public domain or MIT)

`audio-lib/stb_vorbis.c` is stb_vorbis by Sean Barrett (https://github.com/nothings/stb), unchanged. It decodes OGG
sounds. It's offered as public domain (www.unlicense.org) or under the MIT License; Chaos VI uses it as public domain.

## Menyoo DX12

The addresses of the game's ped scale routines (used by the body size effects) are as published in Menyoo DX12's
settings, by joeplenty. No Menyoo code is included.

## Chaos Mod V

The idea, many effect ideas, meta effects, proportional voting and the overlay's message format come from Chaos Mod V
by pongo1231 and its contributors (https://github.com/gta-chaos-mod/ChaosModV). No Chaos Mod V code is included.

## TikTokLive

The TikTok bridge installs and uses the TikTokLive Python library by Isaac Kogan
(https://github.com/isaackogan/TikTokLive) at run time. It isn't included here.

## The game

Chaos VI contains no game code, data or assets. GTA VI is a trademark of Take-Two Interactive. This project is not
affiliated with Rockstar Games or Take-Two Interactive.
