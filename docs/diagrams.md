# Diagrams

Architecture diagrams are [C4](https://c4model.com/) models written in
[PlantUML](https://plantuml.com/) with the
[C4-PlantUML](https://github.com/plantuml-stdlib/C4-PlantUML) library. They are
rendered with Docker, so the only thing you need installed is Docker.
Diagrams that aren't architecture, such as the implementation-plan step
dependencies, are plain PlantUML in the same directory and render the same
way.

| Diagram               | C4 level | Source and rendered SVG |
|-----------------------|----------|-------------------------|
| System context        | 1 | [context.puml][ctx], [context.svg][ctx-svg] |
| Containers            | 2 | [container.puml][ctr], [container.svg][ctr-svg] |
| Controller components | 3 | [component.puml][cmp], [component.svg][cmp-svg] |
| Implementation steps  | – | [step-dependencies.puml][dep], [step-dependencies.svg][dep-svg] |

[ctx]: diagrams/context.puml
[ctx-svg]: diagrams/context.svg
[ctr]: diagrams/container.puml
[ctr-svg]: diagrams/container.svg
[cmp]: diagrams/component.puml
[cmp-svg]: diagrams/component.svg
[dep]: diagrams/step-dependencies.puml
[dep-svg]: diagrams/step-dependencies.svg

## Rendering

```sh
scripts/render-diagrams.sh                               # all diagrams
scripts/render-diagrams.sh docs/diagrams/container.puml  # one diagram
```

The script runs the pinned `plantuml/plantuml` image (version set in the
script) with no network access. C4-PlantUML comes from PlantUML's bundled
stdlib (`!include <C4/C4_Container>`), so nothing is downloaded at render time.
Each `.puml` file renders to an `.svg` with the same name next to it.

## Conventions

- One diagram per `.puml` file in `docs/diagrams/`. The `@startuml` name
  matches the file name.
- Commit the rendered `.svg` together with its `.puml` source, so the docs show
  the diagram without a render step. Re-render after every source change.
- Embed diagrams in the topic docs with a relative image link, e.g.
  `![Containers](diagrams/container.svg)`.
- Mark parts that don't exist yet as planned, as the component diagram does.
