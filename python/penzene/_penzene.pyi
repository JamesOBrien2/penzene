"""Penzene: 2D chemical structures, drawn by the same engine as the app."""

from collections.abc import Sequence


class MissingFile(FileNotFoundError, ValueError):
    pass

class Atom:
    """
    An atom of a Document (read-only; edit through Document: set_label, remove_atoms). (since 0.4)
    """

    def __setattr__(self, name: str, value: object | None) -> None: ...

    @property
    def symbol(self) -> str:
        """
        Element symbol, or the abbreviation (Boc, OMe…) if it has one (since 0.4)
        """

    @property
    def x(self) -> float:
        """Points, x right (since 0.4)"""

    @property
    def y(self) -> float:
        """Points, y down (since 0.4)"""

    @property
    def charge(self) -> int:
        """Formal charge (since 0.4)"""

    @property
    def isotope(self) -> int:
        """
        Mass number (13 for carbon-13, 2 for deuterium); 0 for natural abundance (since 1.3)
        """

    @property
    def label(self) -> str:
        """
        The label drawn instead of the element (Boc, OMe, R, or its own symbol when shown); "" for none (since 2.0)
        """

    @property
    def radicals(self) -> int:
        """Radical electrons, 0 to 2 (since 2.0)"""

    @property
    def partial(self) -> int:
        """Partial charge mark: 1 for δ+, -1 for δ−, 0 for none (since 2.0)"""

    @property
    def color(self) -> str | None:
        """
        Its colour as hex (#rrggbb, #aarrggbb with alpha), or None for the ink; set with Document.set_color (since 2.1)
        """

    def __repr__(self) -> str: ...

class Bond:
    """A bond of a Document (read-only). (since 0.4)"""

    def __setattr__(self, name: str, value: object | None) -> None: ...

    @property
    def a(self) -> int:
        """Index of the first atom (a wedge starts here) (since 0.4)"""

    @property
    def b(self) -> int:
        """Index of the second atom (since 0.4)"""

    @property
    def order(self) -> int:
        """1, 2, 3 or 4 (since 0.4)"""

    @property
    def style(self) -> str:
        """
        How it's drawn, as set_bond_style takes it: 'none', 'wedge', 'partial'… (since 2.0)
        """

    @property
    def color(self) -> str | None:
        """
        Its colour as hex (#rrggbb, #aarrggbb with alpha), or None for the ink; set with Document.set_color (since 2.1)
        """

    def __repr__(self) -> str: ...

class Document:
    """
    A drawing: molecules, arrows and text, as the app holds it. (since 0.4)
    """

    def __init__(self) -> None:
        """An empty drawing. (since 0.4)"""

    @property
    def atoms(self) -> list[Atom]:
        """
        The atoms, in order (their index is what add_bond and hotkeys take) (since 0.4)
        """

    @property
    def bonds(self) -> list[Bond]:
        """The bonds (since 0.4)"""

    @property
    def style(self) -> str:
        """
        Drawing style name, from drawing_styles(); includes saved user styles (since 0.4)
        """

    @style.setter
    def style(self, arg: str, /) -> None: ...

    @property
    def style_settings(self) -> object:
        """
        The current drawing style's measurements as a dict in points (bondLength, lineWidth, fontSize, scriptScale…), as a .penz file's styleSettings holds them. Assigning a dict changes only the keys it names, kept with the drawing: doc.style_settings = {"scriptScale": 1.2}. An unknown key raises KeyError, a value out of range ValueError; setting style afterwards starts from that style again, but keeps the drawing's aromaticCircles, carbonLabels and circledCharges unless the style sets them. (since 2.1)
        """

    @style_settings.setter
    def style_settings(self, arg: dict, /) -> None: ...

    def add_atom(self, label: str = 'C', x: float = 0.0, y: float = 0.0, generic: bool = False) -> int:
        """
        Add an atom: an element, an abbreviation (OMe, Boc…) or a SMILES fragment. Returns its index. With generic=True (since 2.0), any other text is a generic atom as the app takes a typed label (R, R1, X, Ar). (since 0.4)
        """

    def add_bond(self, a: int, b: int, order: int = 1, style: str = 'none') -> None:
        """
        Bond atoms a and b (order 1, 2, 3 or 4), drawn in a style as set_bond_style takes it (since 2.1): style='partial' closes a transition state's ring, which clean() lays out as a ring. ValueError if they are already bonded: set_bond_order and set_bond_style change a bond. (since 0.4)
        """

    def add_eta_bond(self, metal: int, atoms: Sequence[int], style: str = 'none') -> int:
        """
        Bond a metal to two or more neighbouring atoms of a ligand together (an η²-alkene, η³-allyl, η⁵-Cp or part of a ring), drawn to their centre in a style as set_bond_style takes it. Returns the bond's index. The centre is a bare point added at the end of atoms: it follows its atoms and isn't counted in the formula. A neutral carbon among them with only single bonds, such as the CH2 of an allyl drawn C=C-C, gives up one H to the metal, whatever the style. (since 2.1)
        """

    def bond_between(self, a: int, b: int) -> int | None:
        """
        Index of the bond joining atoms a and b in either order, or None if unbonded (including a == b). Invalid atom indices raise IndexError. Look up again after removing atoms or bonds, which reindexes them. (since 2.1)
        """

    def set_label(self, atom: int, label: str, generic: bool = False) -> None:
        """
        Relabel an atom, as add_atom takes a label: an element ("C" undoes a label; show_symbol shows it), an abbreviation or a SMILES fragment (drawn out from it, its new atoms added at the end), or with generic=True any other text (R, X). (since 2.0)
        """

    def set_bond_order(self, bond: int, order: int) -> None:
        """
        Make a bond single, double, triple or quadruple. A wedge, hash or wavy bond becomes plain unless single; other styles stay. (since 2.0)
        """

    def set_charge(self, atom: int, charge: int) -> None:
        """Set an atom's formal charge, -8 to 8. (since 2.0)"""

    def set_radicals(self, atom: int, radicals: int) -> None:
        """
        Set an atom's radical electrons, 0 to 2 (each takes the place of an H). (since 2.0)
        """

    def set_partial(self, atom: int, partial: int) -> None:
        """
        Mark an atom δ+ (1) or δ− (-1), or neither (0); drawn only, not chemistry. (since 2.0)
        """

    def show_symbol(self, atom: int, shown: bool = True) -> None:
        """
        Draw an atom's element symbol even where skeletal style leaves it out (the C of R-N≡C), or (shown=False) hide it again. Its chemistry doesn't change. (since 2.0)
        """

    def set_color(self, atoms: Sequence[int], color: str | None, bonds: Sequence[int] = []) -> None:
        """
        Colour atoms and bonds, as a name ("red") or hex ("#e69f00", "#80e69f00" with alpha); None gives them back the ink. An atom's colour covers its label, charge, radical dots and marks, not its bonds: list those in bonds. (since 2.1)
        """

    def add_fill(self, atoms: Sequence[int], color: str) -> int:
        """
        Shade a ring under its bonds, as the app's ring fill: its atoms (a ring's are put in ring order; otherwise they are the polygon's corners in the order given) and a colour name or hex, usually with alpha ("#4de69f00"). Filling the same atoms again recolours that fill. Returns its index. (since 2.1)
        """

    def set_bond_style(self, bond: int, style: str) -> None:
        """
        Draw a bond as 'none' (plain), 'wedge', 'hash', 'bold', 'dashed', 'wavy', 'interaction' (dotted, not chemistry), 'partial' (forming or breaking in a transition state), 'dative' or 'double-dashed' (two dashed lines). A wedge, hash or wavy bond must be single. A partial single is a σ bond forming or breaking, counted as half a bond and left out of to_smiles(); a partial double is a π bond forming or breaking (one and a half): draw a C=N losing its π bond and the N-C gaining one both as partial doubles, so N gets no H. (since 2.0)
        """

    def add_bracket(self, atoms: Sequence[int], round: bool = False, label: str = '', superscript: str = '') -> int:
        """
        Brackets around atoms, square or round, with a subscript label at the bottom right (n) and a superscript at the top right (‡, •+). Returns its index. (since 2.0)
        """

    def add_text(self, x: float, y: float, text: str) -> int:
        """
        Add free text, (x, y) the left end of its first baseline; formulas get subscripts (H2O, Et3N), labels such as TS1-4mr or INT2 don't. Returns its index. (since 2.0)
        """

    def add_arrow(self, x0: float, y0: float, x1: float, y1: float, kind: str = 'reaction', text_above: str = '', text_below: str = '') -> int:
        """
        Add an arrow from (x0, y0) to (x1, y1) in points: reaction, resonance, equilibrium or retro. Returns its arrow index. Condition text is placed horizontally, centred above/below the arrow as ordinary editable text; it is not attached to later endpoint edits. (since 2.1)
        """

    def move_atoms(self, atoms: Sequence[int], dx: float, dy: float) -> None:
        """
        Move atoms by (dx, dy) points; [] moves all atoms. Duplicate indices move once. (since 2.1)
        """

    def set_position(self, atom: int, x: float, y: float) -> None:
        """Place an atom at (x, y) in points. (since 2.1)"""

    def flip(self, atoms: Sequence[int] = [], horizontal: bool = True) -> None:
        """
        Mirror atoms about their drawn centre, horizontally or vertically; [] means all atoms. As in the app, wedges stay wedges (a mirror reverses chirality) and explicit double-bond sides flip. (since 2.1)
        """

    def rotate(self, atoms: Sequence[int] = [], *, degrees: float, about: tuple[float, float] | None = None) -> None:
        """
        Rotate atoms clockwise by degrees (y points down), about (x, y) in points or their mean position. [] means all atoms; bonds and wedges stay attached. (since 2.1)
        """

    def remove_atoms(self, atoms: Sequence[int]) -> None:
        """
        Remove atoms and their bonds. The atoms after each one removed move down to fill its place, so indices taken before are stale: remove everything in one call. (since 2.0)
        """

    def remove_bonds(self, bonds: Sequence[int]) -> None:
        """
        Remove bonds; their atoms stay. Later bonds move down as in remove_atoms, and atom indices don't change. (since 2.0)
        """

    @property
    def r_sites(self) -> list[int]:
        """
        The numbers of the R sites (atoms labelled R1, R2…, or [1*] and [*:1] in SMILES), sorted. (since 2.0)
        """

    def substitute(self, fragments: dict) -> Document:
        """
        A copy with each R site replaced, from a dict keyed by site (1 or "R1"): an abbreviation (OMe, Ph) or SMILES whose first atom, or the atom bonded to its lone * ("*OC"), takes the site's place; "H" removes it. The scaffold keeps its drawing and wedges. ValueError names a missing or unknown site, an R site with more than one bond, or a fragment that doesn't parse. (since 2.0)
        """

    def hotkeys(self, atom: int, keys: str, bond: int | None = None) -> tuple[int, int]:
        """
        Type hotkeys with this atom as the hotspot (or atom=-1, bond=i for a bond). Returns the final (atom, bond) hotspot. (since 0.4)
        """

    def clean(self, atoms: Sequence[int] = []) -> None:
        """
        Lay out afresh with RDKit; with atoms, only the molecules containing them. (since 0.4)
        """

    def to_smiles(self) -> str:
        """
        Canonical SMILES ("" if the drawing isn't valid chemistry), as CXSMILES carrying only the stereo groups (&1, or1) when there are any. Partial single bonds aren't bonds here, so a transition state gives its reactants as separate molecules. (since 0.4)
        """

    def to_molblock(self) -> str:
        """
        MDL MOL, with the drawing's wedges; V3000 when coordinate bonds require it. (since 0.4)
        """

    def to_inchi(self) -> str:
        """Standard InChI. (since 0.4)"""

    def to_inchikey(self) -> str:
        """Standard InChIKey. (since 0.4)"""

    def to_json(self) -> str:
        """The .penz document (JSON). (since 0.4)"""

    def bounds(self, atoms: Sequence[int] = []) -> tuple[float, float, float, float]:
        """
        Painted bounds (x0, y0, x1, y1) in drawing-style points, without export margin or scale. Includes labels, charges, radicals and the renderer's small antialiasing allowance. [] measures the whole drawing; otherwise measures the selected atoms as a standalone subdrawing, without free text or arrows. Empty drawings return (0, 0, 0, 0). (since 2.1)
        """

    def to_svg(self, *, margin: float = 0.0, background: str | None = None, scale: float = 1.0, mark_valence_errors: bool = True) -> str:
        """
        SVG with the drawing embedded. Options (since 2.1): margin in points (0), background None for transparent or a colour name/hex string, and positive scale (1). As in the app, a set page keeps its full frame. mark_valence_errors=False (since 2.1) draws atoms with too many bonds in their own colour, not red. (since 0.4)
        """

    def to_png(self, dpi: float = 300, *, margin: float = 0.0, background: str | None = None, scale: float = 1.0, mark_valence_errors: bool = True) -> bytes:
        """
        PNG bytes at positive dpi (300). Options (since 2.1): margin in points (0), background None for transparent or a colour name/hex string, and positive scale (1). A set page keeps its full frame. mark_valence_errors=False (since 2.1) draws atoms with too many bonds in their own colour, not red. (since 0.4)
        """

    @property
    def formula(self) -> str:
        """Molecular formula, Hill order, all molecules together (since 0.4)"""

    @property
    def mw(self) -> float:
        """Molecular weight (since 0.4)"""

    @property
    def exact_mass(self) -> float:
        """Monoisotopic mass (since 0.4)"""

    def save(self, path: str) -> None:
        """
        Write .penz (full fidelity), .mol, or ChemDraw .cdxml or .cdx; images go through export(). (since 0.4)
        """

    def export(self, path: str, *, margin: float = 0.0, background: str | None = None, scale: float = 1.0, dpi: float = 300, mark_valence_errors: bool = True) -> None:
        """
        Write .svg, .png or .pdf as the app exports. Options (since 2.1): margin in points (0), background None for transparent or a colour name/hex string, positive scale (1), and PNG dpi (300). A set page keeps its full frame. mark_valence_errors=False (since 2.1) draws atoms with too many bonds in their own colour, not red. (since 0.4)
        """

    def __repr__(self) -> str: ...

def from_smiles(smiles: str) -> Document:
    """A structure from SMILES, laid out in 2D. (since 0.4)"""

def from_json(json: str) -> Document:
    """A Document from .penz JSON (as to_json writes). (since 0.4)"""

def read(path: str) -> Document:
    """
    Open a file: .penz, MOL, ChemDraw .cdxml/.cdx, .rxn, .rdf, a Penzene SVG/PNG/PDF, or every record of an SDF, .smi or .inchi file laid out as a grid; records that can't be read are left out with a UserWarning naming them, as are a .penz file's pages after the first. (since 0.4)
    """

def drawing_styles() -> list[str]:
    """The drawing style names Document.style takes. (since 0.4)"""
