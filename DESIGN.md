# Phantom Air Control Design System

This document translates the supplied interface references into implementation rules for the GTK application. The references are the source of truth for visual direction; application behavior, hardware safety, and control semantics remain unchanged.

## 1. Design Character

The interface is an industrial desktop control surface: precise, restrained, technical, and intentionally flat. It should feel closer to diagnostic hardware software than a consumer dashboard.

Core attributes:

- Dark graphite canvas with warm, low-contrast separators.
- Condensed or monospace typography with uppercase technical labels.
- Peach and burnt-orange accents used for selection, focus, and primary actions.
- Square geometry with no soft cards, pills, floating shadows, or decorative gradients.
- Dense but ordered layouts with strong horizontal alignment.
- Information expressed as rows, tables, readouts, and framed modules.
- Large areas of negative space around compact control groups.

## 2. Color Tokens

| Token | Value | Use |
| --- | --- | --- |
| Canvas | `#101111` | Main workspace |
| Rail | `#111212` | Navigation sidebar |
| Top bar | `#1a1a1a` | Global status and apply action |
| Panel | `#191a1a` | Framed control modules |
| Field | `#111212` | Inputs, dropdowns, nested readouts |
| Hover | `#232323` | Active row hover and nav hover |
| Border | `#594238` | Primary warm technical outline |
| Divider | `#3a302c` | Quiet row separators |
| Text | `#ece4df` | Primary content |
| Muted | `#bca9a0` | Secondary descriptions |
| Dim | `#84766f` | Metadata and inactive states |
| Peach | `#ffb195` | Selected nav, active controls, highlights |
| Orange | `#d65300` | Primary action and strong focus |
| Green | `#69e39b` | Connected and hardware-safe status |
| Red | `#ff756f` | Destructive and error status |

Rules:

- Accent colors are functional, not decorative.
- Borders are warm gray-brown rather than neutral blue-gray.
- No gradients. No translucent glass. No ambient glow.
- Shadows are omitted; hierarchy comes from borders, spacing, and value contrast.

## 3. Typography

The preferred family is `Roboto Condensed`, falling back to `DejaVu Sans Mono`, then `monospace`. A condensed technical face is used globally to reproduce the references consistently on Linux.

Hierarchy:

- Brand: 22-24 px, bold, uppercase.
- Page title: 22-24 px, bold, uppercase.
- Section title: 13-15 px, bold, uppercase, tracked.
- Control label: 12-13 px, medium, uppercase where practical.
- Metadata: 10-11 px, uppercase, tracked.
- Values: 12-14 px, monospace or condensed, high contrast.

Copy rules:

- Navigation labels remain short title case for readability.
- Page and panel headings use uppercase.
- Technical identifiers and state use compact uppercase notation.
- Descriptions are brief and concrete; avoid marketing language.

## 4. Geometry

- Corner radius: `0` everywhere.
- Border: `1px` for panels, rows, inputs, buttons, and status boxes.
- Standard spacing unit: 4 px.
- Page spacing: 24-32 px desktop, 14-18 px compact.
- Panel padding: 16-20 px desktop, 12-14 px compact.
- Row minimum height: 54-64 px.
- Sidebar width: 220-236 px when expanded.
- Content maximum width: 1100-1180 px, centered in available space.

Nested modules may use a darker field background but must remain square and border-defined.

## 5. Application Shell

### Sidebar

- Permanent on wide windows and collapsible below the compact breakpoint.
- Brand and version at top.
- Navigation is a vertical list with icons.
- Selected item uses a subtle dark fill, peach text/icon, and a 2 px peach left rule.
- No profile card. Profile selection belongs in the global status area or a compact sidebar field.

### Top Bar

- Thin, dark status strip separated by a warm border.
- Left side contains the compact brand on narrow layouts or contextual status on wide layouts.
- Connection and profile state are terse technical readouts.
- Apply is a square, high-contrast orange action.
- A sidebar toggle appears when navigation is collapsed.

### Workspace

- Main content scrolls vertically and never horizontally.
- Content is centered using a maximum-width clamp.
- Wide compositions may use two columns.
- Columns stack vertically when their minimum readable widths cannot be maintained.

## 6. Components

### Panels

- Flat panel fill, single warm border.
- Header is separated from content with a single divider.
- Header title and optional right-aligned metadata share one line when space allows.
- Descriptions sit below the heading and remain muted.

### Rows

- Table-like horizontal alignment on wide screens.
- Thin separators instead of individual floating cards.
- Rows may stack label and control vertically on compact screens.
- Index badges are square outlined boxes using two-digit numbering.

### Inputs and Dropdowns

- Dark field fill, warm 1 px border, no radius.
- Focus uses peach/orange border, not a glow.
- Dropdowns expand to available width and must not impose fixed page width.

### Buttons

- Uppercase, square, bordered.
- Primary: orange background with near-black text.
- Secondary: dark fill with warm border.
- Destructive: dark red-tinted fill and red text/border.
- No pills and no shadow elevation.

### Sliders, Checks, and Switches

- Sliders use a thin dark track and square peach thumb.
- Checkboxes are square.
- Switches remain compact and squared as far as GTK permits.
- Values remain visible and aligned near the control.

### Status Messages

- Flat bordered strips.
- Green is reserved for valid/connected state.
- Amber is reserved for warnings and pending action.
- Red is reserved for errors or destructive operations.

## 7. Page Patterns

### Overview

- Wide: large device stage at left, assignments module at right.
- Compact: stage first, assignments second.
- Device artwork remains contained with hotspots transformed against the actual rendered image.
- Summary statistics appear as a compact technical readout strip, not separate cards.

### Buttons

- Six full-width assignment rows.
- Each row exposes index, physical control name, current action, and selector.
- On compact widths the selector moves below the label block.

### Sensitivity

- DPI stages behave as a technical table.
- Stage number, enabled state, DPI selector, and color stay visually aligned.
- Pointer behavior occupies a separate framed module.

### Lighting

- Controls form a structured parameter panel.
- Effect, color, brightness, speed, and direction remain visually distinct.
- Preview is a secondary action; global Apply remains the primary commit.

### Macros and Device

- Use stacked technical modules with full-width controls.
- Macro events read as ordered table rows.
- Recovery actions are visually isolated from normal device operations.

## 8. Responsive Behavior

The interface must work from approximately 720 x 560 upward without horizontal clipping.

Breakpoints:

- Wide (`> 1040 px`): sidebar visible, overview columns horizontal, generous page spacing.
- Medium (`760-1040 px`): sidebar becomes overlay navigation; content retains desktop row layout where possible.
- Compact (`< 760 px`): reduced margins, overview columns stack, stats wrap/stack, fixed-width selectors become fluid, long action rows stack vertically.

Implementation requirements:

- Use `Adw.OverlaySplitView` for collapsible navigation.
- Use `Adw.Breakpoint` for shell-level collapse.
- Use width-aware orientation changes for page compositions that cannot be expressed with CSS alone.
- Use `Adw.Clamp` to center and cap readable content width.
- Every page lives in a vertical `Gtk.ScrolledWindow` with horizontal scrolling disabled.
- Avoid hard width requests on user controls unless the value is a true minimum.
- Any size request used for artwork must be paired with vertical scrolling and responsive orientation.

## 9. Non-Goals

- Do not imitate a web dashboard.
- Do not use soft rounded cards, floating glass surfaces, gradients, glows, or large shadows.
- Do not hide existing controls or simplify away functionality.
- Do not alter profile persistence, hardware writes, device polling, macros, or input service behavior.
