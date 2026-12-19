# nauty-ffi

Lean 4 FFI bindings to the dense canonical-labelling and automorphism-group
surface of
[nauty](https://users.cecs.anu.edu.au/~bdm/nauty/) 2.9.3.

# Quickstart

Add the package to `lakefile.toml`:

```toml
[[require]]
name = "NautyFFI"
git = "https://github.com/leanprover/nauty-ffi.git"
rev = "main"
```

Then import the package and build normally:

```lean
import NautyFFI
```

```sh
lake build
```

The package builds its vendored C sources directly and needs only a C11
compiler in addition to the Lean toolchain. Linux and macOS are supported.

# Functionality

The public API is intentionally small:

```lean
NautyFFI.canonicalize :
  NautyFFI.Graph → Except String NautyFFI.CanonResult

NautyFFI.findIso :
  NautyFFI.Graph → NautyFFI.Graph →
    Except String (Option (Array Nat))

NautyFFI.isIso :
  NautyFFI.Graph → NautyFFI.Graph → Except String Bool

NautyFFI.automorphisms :
  NautyFFI.Graph → Except String NautyFFI.AutResult
```

- `NautyFFI.canonicalize` accepts a vertex-coloured undirected simple graph
  and returns nauty's canonical labelling together with its canonical form.
  The form consists of the ordered colour-cell sizes and the canonical
  adjacency upper triangle in row-major order.
- `NautyFFI.findIso` compares two canonical forms and, when they agree,
  returns the forward vertex transporter obtained from the two labellings.
- `NautyFFI.isIso` is the corresponding Boolean isomorphism test.
- `NautyFFI.automorphisms` returns the colour-preserving automorphism group
  from the same `densenauty` run: the generators nauty passes to
  `userautomproc` (in emission order), the vertex orbits (`orbits`, each entry
  the least vertex of its orbit) and orbit count (`stats.numorbits`), and the
  group order.

The group order is reported exactly as a `Nat`: the product of the level
indices nauty passes to `userlevelproc`. nauty's own floating-point report,
`stats.grpsize1 * 10 ^ stats.grpsize2`, is also returned as the `grpsize1` and
`grpsize2` fields; it is exact only while the order fits a double's mantissa.

| Operation | nauty source | Checked against `hex-graph-iso` fixtures |
|---|---|---|
| canonical labelling and form | `lab`, `canong` | `canonLab`, `cellSizes`, `canonTri` |
| isomorphism and transporter | two canonical labellings | named Petersen/Kneser/prism pairs |
| automorphism generators | `userautomproc` emissions | `gens`, entry by entry in order |
| vertex orbits and count | `orbits`, `stats.numorbits` | `orbits`, `numOrbits` |
| group order | `userlevelproc` indices; `stats.grpsize1/2` | `order` |

Inputs are validated for square symmetric loopless adjacency, in-range
colours, and nonempty ordered colour cells before the native call.

The binding uses dense nauty with the option set pinned by `hex-graph-iso`.
Sparse nauty, Traces, and digraphs are out of scope.
Coverage expands in lockstep with `hex-graph-iso`; this package does not run
ahead of the verified library's surface.

The [API reference](https://leanprover.github.io/nauty-ffi/api/) is generated
with docgen4. A short [Verso manual](https://leanprover.github.io/nauty-ffi/manual/)
introduces the data model and works through a complete example. The same
example can be run locally with:

```sh
lake exe nautyffi_example
```

Documentation dependencies are isolated from the library in `docbuild`. To
build both sites locally:

```sh
cd docbuild
lake build NautyFFI:docs nautyffi_manual
lake exe nautyffi_manual --output ../_out
```

The API reference is written to `docbuild/.lake/build/doc`; the manual is
written to `_out/html-multi`.

# Verification

This is an unverified convenience package around native code. It does not
provide proof-producing results. Users who need the verified surface should
use [`hex-graph-iso`](https://github.com/leanprover/hex-graph-iso) instead.

The test executable checks canonical forms and labellings, and on every
`graphisoautos` record the generators, orbits, orbit count and group order, in
process against the committed `hex-graph-iso` conformance fixtures. It also
checks independently that every generator is a colour-preserving automorphism,
and that the Petersen graph has a group of order 120 with one vertex orbit and
four generators:

```sh
lake build nautyffi_tests
lake exe nautyffi_tests
```

`nauty-ffi` is not, and must not become, a dependency of the shipped
`hex-graph-iso` library. The latter remains pure Lean. The `hex-dev` monorepo
uses this package only in its conformance and benchmark tooling, complementing
the separate Python-driven nauty shim oracle.

## Lean toolchain

This repository tracks every Lean release candidate and stable release; the current
version is in [`lean-toolchain`](lean-toolchain). It is kept current by an AI agent, see
[kim-em/toolchain-bumps](https://github.com/kim-em/toolchain-bumps).

## Vendored nauty

`vendor/nauty-2.9.3` contains the minimal unmodified source subset from
`https://users.cecs.anu.edu.au/~bdm/nauty/nauty2_9_3.tar.gz`. The archive's
SHA-256 is
`9fc4edae04f88a0f5883985be3b39cf7f898fd6cc96e96b9ee25452743cc1b5b`.
The two generated configuration headers are the output of running the
archive's `configure` script; the vendored directory records that provenance
and a SHA-256 for every file.

nauty releases 2.6r3 and later, including 2.9.3, are Apache License 2.0. The
upstream `COPYRIGHT` notice and `LICENSE-2.0.txt` from the pinned archive are
included verbatim in the vendored directory. This package's Lean and bridge
code is also Apache-2.0 under the repository's root `LICENSE`.

# Contributing

This is the canonical, standalone repository for `nauty-ffi`; develop changes
and open pull requests here. `hex-dev` may pin this package for unverified
in-process conformance testing, but it does not publish or own these sources.
