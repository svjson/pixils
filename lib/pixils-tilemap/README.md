# Pixils Tilemap

`pixils-tilemap` is the runtime tilemap model and renderer used by Pixils
tilemap applications. It keeps the runtime data shape small: maps have
dimensions, tile size, layers, tilesets, optional terrain sets, and optional
terrain-stamp rules. The package does not own editor state, save dialogs, or UI
workflow; those live in higher-level packages and applications.

Install it from a Pixils package with:

```roo
{:dependencies {pixils-tilemap {:path "../../lib/pixils-tilemap"}}}
```

Adjust the relative path to match the package location.

Use the runtime model namespace for map geometry, layer editing, and tile
lookup:

```clojure
(ns game.map
  (:require [pixils.tilemap.model :as tilemap]))

(def tilesets
  [{:id :game
    :tiles [{:id :floor :type :color :color {:r 0x30 :g 0x30 :b 0x30}}
            {:id :wall :type :sprite :image :game/tiles :source {:x 0 :y 0 :w 16 :h 16}}]}])

(def level
  (let [tilemap {:width 4
                 :height 3
                 :tile-size 16
                 :layers []}
        ground (tilemap/filled-layer tilemap
                                     {:id :scene/ground
                                      :tileset :game
                                      :tile :floor})
        tilemap (tilemap/add-layer tilemap ground)]
    (tilemap/set-layer-cell tilemap :scene/ground {:x 1 :y 1} :wall)))
```

Layer cells store tile refs. A tile ref can be a tile id keyword, a numeric
index into the layer tileset, or `nil` for no tile. Terrain layers use
`:data-kind :terrain` and `:terrain-set`; tile layers use `:data-kind :tile-ref`
and `:tileset`.

When tilesets use property sets, applications can bake the effective property
values onto each tile before runtime lookup:

```clojure
(def runtime-tilesets
  (tilemap/apply-tilesets-property-defaults property-sets tilesets))

(def wall
  (tilemap/tile-in runtime-tilesets :game :wall))

(get (:properties wall) :blocked)
```

`apply-tilesets-property-defaults` applies property-set defaults, then tileset
defaults, then per-tile values. `apply-terrain-sets-property-defaults` does the
same for terrain sets and terrains.

Sparse layer patches update existing map layers without assigning game-specific
meaning to the cells:

```clojure
(tilemap/apply-layer-patch
 tilemap
 {:layer-id :scene/ground
  :cells [{:pos {:x 1 :y 1} :tile :wall}
          {:pos {:x 2 :y 1} :tile nil}]})
```

Use `:tile` for tile refs, or `:value` when the layer stores another cell value
shape. Patch positions outside the map are ignored. Bounds checks use
`pixils.tilemap.model/in-bounds?`, which checks the map rectangle through
`pixils.rect/inside?`.

Render a map with `pixils.tilemap.render/tilemap!`:

```roo
(ns game.view
  (:require [pixils.tilemap.render :as render]))

(defun render-level! [state ctx]
  (render/tilemap! (:tilemap state)
                   {:tilesets (:tilesets state)
                    :terrain-sets (:terrain-sets state)
                    :offset (:camera state)
                    :zoom (:zoom state)
                    :target-rect {:x 0 :y 0 :w 320 :h 180}
                    :show-grid? (:show-grid? state)}))
```

Useful renderer options:

- `:tilesets` supplies tile definitions referenced by tile layers.
- `:terrain-sets` supplies terrain definitions referenced by terrain layers.
- `:layers` selects tilemap layer IDs in the order supplied. Without it,
  layers render in tilemap order.
- `:hidden-layers` skips layers selected by ID or zero-based index. IDs resolve
  against the effective `:layers` ordering, and unknown IDs are ignored.
- `:offset` scrolls the rendered map in pixels.
- `:zoom` scales tile size for rendering.
- `:target-rect` clips rendering and limits work to visible cells.
- `:scaling` defaults to `{:mode :tilemap}`: render at natural tile size and
  scale the visible result with linear interpolation. `{:mode :tiles}` scales
  each tile directly. Tilemap scaling uses the current render surface when
  `:target-rect` is absent. If its offscreen texture is unavailable, rendering
  uses direct tile scaling for that pass.
- `:tile-substitutions` maps tile refs to replacement tile refs, or maps with
  `{:tile replacement :render-opts opts}`.
- `:show-grid?` draws the grid overlay: `true` uses its default color, while a
  color value draws it in that color.

`render/tilemap!` always uses the package's native renderer. Callers do not opt
in; unsupported layers and tile references are ignored for that render pass.

For tile-ref layers, the native renderer resolves keyword and numeric tile refs
against `:tilesets` from the tilemap followed by `:tilesets` from the render
options; an explicitly supplied `:prepared-tilesets` lookup takes precedence.

Prepared tile-stack layers use this direct-definition shape:

```clojure
{:width 40
 :height 25
 :tile-size 32
 :layers [{:id :scene
           :kind :prepared-tile-stack
           :tiles [[[{:type :sprite
                      :image :game/tiles
                      :source {:x 0 :y 0 :w 32 :h 32}}]
                    []
                    nil]]}]}
```

Prepared tile-stack cells contain actual tile definitions, not tile ids or
terrain refs. `nil` and `[]` both mean "draw nothing" for a cell. This shape is
useful when an application keeps a render map that is patched as state changes,
so rendering can draw the prepared cells directly.

Supported tile definitions in the native path are:

```clojure
{:type :sprite :image :game/tiles :source {:x 0 :y 0 :w 32 :h 32}}
{:type :image  :image :game/portrait}
{:type :color  :color {:r 0 :g 0 :b 0 :a 128}}
```

Sprite and image tiles can opt into explicit draw geometry when their visual
asset is larger than the logical map cell:

```clojure
{:id :tall-wall
 :type :sprite
 :image :game/tiles
 :source {:x 0 :y 0 :w 16 :h 32}
 :draw-offset {:x 0 :y -16}}
```

`:draw-offset` is relative to the logical cell origin in unscaled tile pixels.
`:draw-size` can be supplied to override the source dimensions; otherwise the
source rect or image size is used. The renderer pads visible ranges for these
tiles so an oversized sprite can still draw when its anchor cell is just outside
the viewport.

The native renderer ignores non-hidden layers and tile references it does not
yet support. It supports ordinary `:data-kind :tile-ref` and `:terrain`
layers, `:tile-stack` and `:prepared-tile-stack` layers, grid overlays, and
tile substitutions.

Use `pixils.tilemap.render/tile!` to draw one tile by reference or from an
already-resolved definition:

```roo
(ns game.tile
  (:require [pixils.tilemap.render :as tile-render]))

(tile-render/tile! tileset :wall {:pos {:x 8 :y 8}})
(tile-render/tile! tile-definition {:rect {:x 8 :y 8 :w 32 :h 32}
                                    :zoom 2})
```

`:pos` draws at the tile's intrinsic size; tiles without one require `:rect`.
`:rect` is a tile-cell area, so image and sprite content is fitted within it.
Both forms use the same tile-type behavior, including the background for image
tiles. An absent reference draws nothing; a supplied invalid definition draws
the missing-tile marker when its placement has an area.

Use `pixils.tilemap.resources/ensure-render-input-resources!` before rendering
runtime input that carries resource bundle declarations. It creates only the
image resources used by the supplied tilesets:

```clojure
(ns game.resources
  (:require [pixils.tilemap.resources :as resources]))

(resources/ensure-render-input-resources!
 {:resources {:bundles {:game {:images {:tiles {:file-name "tiles.png"}}}}}
  :tilesets tilesets})
```

`pixils.tilemap.projection` derives a renderer-facing tilemap projection from
terrain layers and terrain-stamp rules:

```roo
(ns game.projection
  (:require [pixils.tilemap.projection :as projection]))

(projection/prepare-tilemap tilemap
                            {:terrain-sets terrain-sets
                             :rulesets rulesets})
```

Projection can also apply stable weighted tile substitutions after terrain
preview tiles and terrain-stamp output have been resolved. Rules target a tile
inside a tileset; choices are selected by a deterministic hash of `:seed`, `x`,
and `y`, so full-map and rect projections agree:

```roo
(projection/prepare-tilemap {:width 5
                              :height 1
                              :tile-substitution-rules [{:tileset :world
                                                         :tile :floor
                                                         :seed 7
                                                         :choices [{:tile :floor
                                                                    :weight 4}
                                                                   {:tile :floor-crack
                                                                    :weight 1}]}]
                              :layers [{:id :ground
                                        :tileset :world
                                        :tiles [[:floor :floor :floor :floor :floor]]}]})
```

Include the original tile as one of the choices when it should remain part of
the output distribution.

`prepare-region` does the same for a sub-rectangle, useful for palette
previews, dirty-region updates, and tests.

`pixils.tilemap.string-map` is a compact test and fixture format. It converts
between tilemaps and arrays of strings using each tile's `:char`:

```clojure
(ns game.fixtures
  (:require [pixils.tilemap.string-map :as string-map]))

(string-map/string-map->map ["..WW"
                             ".P W"]
                            {:tilesets tilesets
                             :tileset :game
                             :layer {:id :scene/level}})

(string-map/map->string-map tilemap
                            {:tilesets tilesets
                             :layers [:scene/level]})
```

Run the package tests with:

```sh
make test
```
