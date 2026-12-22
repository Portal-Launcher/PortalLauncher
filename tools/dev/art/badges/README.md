# Badges

Each badge is a small 3D scene, traced once on a graphics card into pictures. The launcher only shows the pictures.

    node tools/dev/art/badges/render.mjs            # then open http://localhost:8123 in a browser with WebGL 2
    node tools/dev/art/badges/render.mjs --pack     # turns what the page saved into the files the launcher ships

What comes out, in `launcher/qml/Portal/images/badges`:

| File | What it is |
| --- | --- |
| `<id>.webp` | the badge turned once round in 48 steps, 8 across, 84 px each: beside a name |
| `<id>-large.webp` | the same at 320 px: brought close |
| `<id>-mark.png`, `<id>-mark-light.png` | a drawing of its own for 16 px text, from `marks.js`, on the dark look and on the light one |

`images/firsts/<key>.webp` are the firsts of a life in Minecraft, drawn as pixels with a thickness in `firsts.js` and
traced in the same room; `?firsts` renders only those. `?quick&at=0,8,16` gives a few turns of the badges.

A new badge is three things: a `map_<id>` and its materials in `scenes.glsl`, a drawing in `marks.js`, and a name and a
sentence in `launcher/qml/Portal/people/PeopleWords.js`. The service has the list of badges and is the only one that gives them.
