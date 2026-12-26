# For CHANGES.md (2026-12-26)

## Morning: soft shapes, graphs in order

**Rebuild and install edaxc**, then rebuild programs and plugins. No change to the language. Nothing was committed.

- **`std::modeling`:** `cone`. New fields: `sdf_cone`, `sdf_ellipsoid`, `sdf_limb` (a skin over a line of oval cross sections, turned along `up`), `sdf_mirrored`. The mesh of a field lies on its surface (its points are moved there), and only blocks near the surface are
  sampled, so `sdf_max_samples` is 384 now (192 before).
- **`std::graph::tidy(doc, lib, look)`** (new file `std/graph/layout`): puts a graph with steps in order. The editor has a button for it.
- **`std::graph` formulas:** `smoothstep(a, b, x)`, `noise(p)`.
- **`std::ui`:** a combo can hold an icon of its own (`icon_in_next_combo`, `combo_icon_clicked`); `folder_view.opens` says which files its pickers offer to open, `open_request` which one was asked for.
