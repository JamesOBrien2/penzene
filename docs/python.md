# Python

```sh
pip install penzene
```

Publication-quality 2D chemical structures from Python, drawn by the same engine as the [Penzene](https://github.com/JamesOBrien2/penzene) desktop app.

```python
import penzene as pz

doc = pz.from_smiles("CC(=O)Oc1ccccc1C(=O)O")  # aspirin
doc.clean()
doc.export("aspirin.svg")        # identical to the app's export (also .png, .pdf)
doc.save("aspirin.penz")         # open and keep editing in the app
doc.formula, doc.mw               # ('C9H8O4', 180.16…)
doc                               # renders inline in Jupyter

# Build with hotkeys: from H2N-CH3, "52n142o" makes L-Ala-L-Ala
m = pz.Document()
n = m.add_atom("N"); c = m.add_atom("C", x=14.4); m.add_bond(n, c)
m.hotkeys(c, "52n142o")

# Correct an imported drawing in place
d = pz.read("scheme.cdxml")
d.set_label(3, "OMe"); d.set_bond_order(5, 2)
d.remove_atoms([7, 8])           # indices from before the call; later atoms move down

# Highlight: an atom's colour covers its label, charge and radical dots; bonds are listed apart
d.set_color([2], "#e69f00", bonds=[d.bond_between(1, 2)])
d.add_fill([0, 1, 2, 3, 4, 5], "#4de69f00")  # shade a ring under its bonds (alpha first)

# A transition state: reactants from SMILES, the ring closed with partial bonds, then clean()
ts = pz.from_smiles("CS.CN=Cc1ccccc1")        # MeSH + PhCH=NMe
h = ts.add_atom("H")
ts.add_bond(1, h, style="partial"); ts.add_bond(h, 3, style="partial"); ts.add_bond(4, 1, style="partial")
ts.set_bond_style(ts.bond_between(3, 4), "partial")  # C=N losing its π bond
ts.clean()                                     # an even four-membered ring

# Allylpalladium chloride: a metal bonded to three carbons together
allyl = pz.from_smiles("C=CC")
pd = allyl.add_atom("Pd", x=allyl.atoms[1].x, y=allyl.atoms[1].y + 24)  # in the open side
allyl.add_bond(pd, allyl.add_atom("Cl", x=allyl.atoms[pd].x, y=allyl.atoms[pd].y + 16))
allyl.add_eta_bond(pd, [0, 1, 2])              # to their centre; allyl.formula is "C3H5ClPd"
```

Also: `pz.read(path)` for `.penz`, MOL, ChemDraw `.cdxml`/`.cdx` and more; `to_smiles()`, `to_molblock()`, `to_inchi()`, `to_inchikey()`, `to_svg()`, `to_png(dpi)`; `doc.style = "RSC"` (or `"ACS 1996"`, `"JDP"`), and one measurement at a time with `doc.style_settings = {"scriptScale": 1.2}`; abbreviations such as `add_atom("Boc")`.

Penzene brings its own copy of Qt. Loading it into a process that already has PySide6 or PyQt (for example Jupyter with a Qt event loop) may conflict; the plain Jupyter kernel is fine.

Every function and property: [Python API reference](python-api.md). A worked example with sample
files: [Batch rendering from Python](tutorials/python-batch.md).
For inline display, independent edits and reopening exported documents, try
[Penzene documents in Jupyter](tutorials/jupyter.md) and its downloadable notebook.

## R-group libraries

A scaffold's R sites are atoms labelled R1, R2… in a drawing, or numbered wildcards in SMILES (`[1*]`
or `[*:1]`). `substitute` fills them in. The fragment's first atom takes the site's place; with a `*`,
the atom bonded to it does (`"*C(F)(F)F"`). An abbreviation such as `"OMe"` works too, and `"H"` removes
the site. The scaffold keeps its drawing, so its wedges and stereochemistry survive.

```python
import csv
import penzene as pz

core = pz.from_smiles("[1*]c1ccc([2*])cc1")
core.r_sites                                    # [1, 2]
core.substitute({"R1": "OMe", "R2": "*C(F)(F)F"}).export("example.svg")

# One SDF record per row; each column (ID, R1, R2…) is kept as a data field
with open("substituents.csv") as f:
    failed = pz.write_library(core, csv.DictReader(f), "library.sdf")
# or every combination of value lists
failed = pz.write_library(core, pz.combinations({"R1": ["H", "Cl", "OMe"], "R2": ["Me", "CN"]}), "grid.sdf")
for row, reason in failed:                      # rows that made no record, and why
    print(row, reason)
```

Records are written one at a time, so a long table never sits in memory. A row with a missing site,
an unknown site or a fragment that doesn't parse is reported, not skipped silently.

## Stability

From 1.0 the module follows [semantic versioning](https://semver.org):

- **The public API is what `penzene.__all__` lists**: `Document`, `Atom`, `Bond`, `read`,
  `from_smiles`, `from_json`, `combinations`, `write_library`, `drawing_styles` and `__version__`, with their methods and properties.
  Their argument names and order and their return types are stable too. Names that start with an
  underscore, such as `penzene._penzene`, can change in any release, as can `repr()` strings and the
  exact bytes of SVG and PNG output.
- **Every public name says when it arrived**: its docstring, and the
  [API reference](python-api.md), ends with "(since X.Y)".
- **Minor releases (1.1, 1.2…) only add.** New functions, methods and optional arguments; existing
  calls keep working and return the same kinds of values.
- **Removing or changing something takes a deprecation first.** It keeps working for at least one
  minor release while raising a `DeprecationWarning` that names the replacement, and goes in the
  next major release. The [changelog](https://github.com/JamesOBrien2/penzene/blob/main/CHANGELOG.md)
  lists each deprecation.
- **Drawings may look slightly different between releases** as the layout and rendering improve.
  The chemistry (SMILES, InChI, formula) of a document doesn't change.

The package ships type stubs (`py.typed`), so editors and type checkers see every signature and
docstring.
