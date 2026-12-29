# Changelog

What's new in each release. The app shows its own version's section once after an update:
a bullet with a **bold title** is a highlight (with an optional `<!-- icon: name -->` from
`resources/whatsnew/`); the rest are listed as text.

## Unreleased

- An atom labelled R0 keeps its label when saved as MOL.
- Screen readers name the list in Check Structure.
- Zoom In works again after Fit to Window has zoomed out to a very wide drawing.
- A TLC spot's Rf keeps the font, size, bold or italic it is given.
- Clean no longer turns a three-coordinate metal complex with a chelate round.
- A JCAMP file with only an imaginary table says that, instead of asking for the FID to be processed.
- Picking a colour, a ring fill or an element from its menu marks that tool's group on the tool rail.
- Copy As SMILES, SMARTS, InChI and InChIKey keep the clipboard, and say so, when the structure isn't valid.
- An & in a file, page or drawing style name shows in the menus and page tabs.
- Drawing Styles lists a saved style once, can open one at the smallest line width, keeps a double-bond gap of 0 pt, and previews the drawing's own carbon labels.
- An isotope pattern that can't be written, and a drawing that can't be printed, are reported as such.
- A failed Save As to Penzene 1.x no longer makes the next Save write the open file in that format.
- A template whose name starts with a dot is listed.
- Going from the System theme to Light or Dark changes the title bar and system dialogs too.
- Custom colours come back exactly from .cdx, not one step darker.
- More .cdx files open: with a dipole arrow's flag stored as a value, or damaged text or text styles. One with thousands of bonds between missing atoms no longer takes minutes.
- A CDXML arrow with `ArrowheadTail="None"` is a plain arrow, not a double-headed one.
- On macOS, the copy of a text that a .cdx holds for older programs has a ? for a character its font lacks, instead of stopping there.
- Python's `set_bond_order` keeps a partial, bold, dashed or other style that a multiple bond can have, and drops only a wedge, hash or wavy one.
- Python's `add_eta_bond` raises ValueError for an atom that isn't a metal, as `add_atom` and `add_text` do for a position, and `style_settings` for a value, that is NaN or infinite.
- Python's error for a missing file comes back from a process pool as the FileNotFoundError it is.
- `penzene --render` takes a reaction SMILES, reads a SMILES that is also a folder's name, and names an unreadable file once. A missing .svg, .png or .pdf is an error for `--descriptors` too.
- Finder offers Penzene for .inchi files, and Linux desktops for .mol, .sdf, .rxn, .rdf, .cdxml, .cdx, .smi and .inchi. The AppImage has Penzene's own icon and file types.
- Python's `combinations` and `write_library` have type annotations.
- OEt, NMe2, NHBoc, SO3H, COOH, CH2OH, MgBr, CO and phosphines at the left of their bond are written from the other end (EtO, Me₂N), so that the bond meets the right atom.
- PDFs keep the drawing's exact size, instead of snapping to a nearby paper size and cutting its edge off.
- An aromatic circle in a ring drawn in perspective is tilted with it, and a metal's η bond to a fused ring always draws its circle.
- `M^-1` in a text raises the 1 as well as the minus.
- The page Penzene starts with has the drawing style set in Preferences for new documents.
- Double-clicking a template inserts it once, not twice.
- On Windows, a file whose name has letters of another script opens on a double-click.
- The second of two quick clicks counts with the drawing tools: Charge gives +2, and a single bond becomes triple.
- A compound number or a TLC spot's Rf typed over with one that is put back no longer vanishes from the canvas.
- Double-clicking a variable attachment, or pressing Space on it, selects its ring too.
- The [M−H]⁻ HRMS line works with every hydrogen drawn, and an ion that would be neutral gives no line instead of m/z inf.
- Python's `write_library` reports a CSV row that stops short, and one that gives a carbon five bonds, instead of stopping or writing it, and keeps notes of several lines inside their data field.
- Python's `add_bond` raises ValueError for two atoms already bonded, instead of doing nothing.
- Python's `hotkeys` leaves a relabelled η-bond centre whole when a later key is refused.
- SD files keep the records whose title starts with `#`, which were skipped as comments, and a .smi line's CXSMILES extension (`|&1:1|`) is read as part of the structure instead of its name.
- RXN and RDF files keep a reaction's agents, on saving and on opening.
- JCAMP-DX spectra with a packed line such as `0E0` are read right, instead of taking it for a number in scientific notation.
- A molfile copied as text pastes when its title line is blank.
- Saving to ChemDraw files and back keeps the charge and isotope of an atom shown with its own symbol, a dashed double bond on a page with a metal, a semicircular arrow's bend, and in .cdx a Japanese, Chinese or Cyrillic font. Equilibrium arrows get their proper spacing.
- A carbon a ChemDraw file spells out (C, CH₃) is shown.
- ChemDraw files without a BondLength open at the right size, and a control character in a .cdx text no longer makes the file unreadable. On macOS, old .cdx text of an unknown character set keeps its accented letters.
- Clean keeps an η-bound metal's distance and direction from its ligands, instead of moving it closer each time until it sat on the ring.
- Rotating an η complex in 3D keeps its ligands face-on to the metal, and a sandwich straight, instead of dropping the metal onto the ring.
- Metal complexes read from SMILES or cleaned: chelates (en, dppe, oxalate, terpyridine, salen, porphyrin) close their rings at normal bond lengths instead of crossing them or stretching the metal's bonds up to 13 times, as those to an alkyl such as CC[Mg]Br were too.
- An alkenyl on a metal, as in [Mg](Br)/C=C/C, is drawn with its E/Z instead of straight.
- Typing NH3 or OH2 on a metal's O⁻ replaces the charge too.
- Replacing an R site from Python keeps the fragment's stereochemistry: a stereocentre or E/Z double bond at its attachment point could come out inverted or undefined.
- An E/Z double bond next to a stereocentre's wedge keeps its geometry in SMILES, instead of being written as undefined.
- Remove Explicit Hydrogens keeps a metal's hydrides, which it deleted, and hydrogens typed on a ligand (NH₃ in cisplatin) are no longer counted twice once they are drawn.
- SMILES with three or more unpaired electrons on an atom, such as [N] and [C], no longer gain hydrogens on opening.
- ChemDraw files keep their coordinates and stereochemistry where the system's decimal separator is a comma (German, French): opening one lost its wedges, and a saved .cdx was flattened to a line.
- .cdx files with a font name containing `&`, `<` or `"`, or a text of 64 KB or more, open again; damaged .cdx files are refused or read instead of crashing Penzene; and a CDXML η bond that lists an atom twice no longer saves a .penz that can't be reopened.
- Pointing, dragging and zooming with many atoms selected no longer lags: the selection's tint is kept until the drawing or the selection changes, and is built much faster when it does. An arrow or text over a selected ring no longer leaves holes in the tint.
- Save As adds the chosen format's extension where the file dialog doesn't, instead of writing a MOL file without the drawing's text and arrows and calling it saved.
- Python's `read` and the command line say when a .penz file has more pages than the first, which is all they read; saving over the file from Python loses the others.
- A template that can't be written, on a full disk say, leaves the old one of that name in place and says so.
- Moving the pointer, dragging out a bond and selecting by rectangle or lasso stay quick on large drawings: the canvas keeps the drawn page and grid instead of redrawing them at every move.
- Text being typed is kept when a command such as Clean Structure or Flip changes the drawing.
- Undo in the middle of a mouse drag ends the drag, instead of bringing back what was undone or crashing.
- Fixed crashes on pasting a variable atom's legend on its own, and on Delete at an atom of an η bond.
- Check Structure's list follows the drawing as it is edited, instead of pointing at atoms that have moved or gone.
- The NMR panel stays quick with a large experimental spectrum on high-resolution displays: moving the pointer or editing no longer redraws every sample.
- Rotating a selected molecule in 3D no longer slows down with the other molecules on the page, and works when one of them has an impossible valence.
- Python loops that look atoms up through `doc.atoms[i]` or `doc.bonds[i]` run many times faster in large drawings. Atoms, bonds and lists a script keeps are now true snapshots: they no longer change, or turn into garbage, when the drawing is edited, so read `doc.atoms` again after an edit.
- Saved drawing styles no longer slow down drawing, exporting, starting the app or opening the templates panel: drawings in a built-in style don't read the saved styles' files.
- A TLC spot's Rf label dragged away returns beside its spot as soon as it is let go, instead of staying where it was dropped until the next edit (#783).
- Editing, moving and undoing stay quick in drawings with many compound numbers, above all with many pages.
- Large PNGs exported from Penzene open up to about 3.5 times faster. Very large ones that were refused now open, as do ones whose picture is damaged but whose drawing is intact.
- Looking a compound up on PubChem, or checking for updates, gives up after 15 seconds even when the reply trickles in, instead of holding the window for longer (#784).
- An η bond to an allyl, another odd run or a whole ring draws a curve along the atoms it holds, with single bonds, as IUPAC recommends, and ends on it; alkenes and dienes keep their double bonds. An allyl's labelled end carbon reads CH₂, not CH₃ (#766).
- A bold bond's ends are cut along the double bonds beside it, and a bold double bond's along its neighbours, so a ring's bold front edge has no step at its corners (#763).
- Undo history takes far less memory in large drawings: a step keeps only the parts it changed, and a page keeps its last 1,000 steps (#785).
- A metal can be bonded to a chosen run of neighbouring atoms (an η²-alkene, an η³-allyl, three atoms of a ring): Python's `add_eta_bond(metal, atoms)`, or select them and choose Structure → Join Fragments. The bond meets the atoms' centre, follows them and is saved with the drawing (#758).
- Double bonds in a ring drawn in perspective, as under a metal, keep a full inner line, evenly inset, instead of a stub or dot on the steep edges (#757).
- Editing with predicted NMR shifts shown is about three times faster (#786).
- Predicted NMR shifts update when only an atom's typed hydrogens, or the atoms a metal's η bond holds, change (#791).
- The inner line of a double bond in a ring drawn in perspective stops clear of a bold front edge or a wedge's wide end beside it, instead of touching it (#765).
- Two wedges that meet at their wide ends, as on a bridging CH₂, share a mitred corner instead of leaving a notch.
- Clean lays out a transition state's ring through its partial bonds, and Python's `add_bond` takes `style="partial"`, so an S–H···N or S–H···O=C ring needs no stand-in atoms (#744).
- Python's `Document.style_settings` returns the current style's measurements and takes a partial dict, so one setting such as `scriptScale` can change without writing a full style (#732).
- Python can colour atoms and bonds with `set_color` and shade rings with `add_fill`; `Atom.color` and `Bond.color` read them back (#731).
- Text subscripts only the counts of formulas (H₂O, Et₃N, B₂pin₂), so calculation labels such as TS1-4mr, INT2 and E2 keep their digits on the baseline (#743).
- Transition-state rings whose π bonds shift (a C=N losing its π bond while the N–C gains one, both partial doubles) are no longer marked as valence errors, keep their formula and SMILES, and keep their partial doubles through Clean (#742).
- Python exports take `mark_valence_errors=False` to draw atoms in their own colour instead of red, and turning valence marking off no longer leaves an error ring on unlabelled atoms (#730).
- Documented the dependency work and browser limitations for a possible WebAssembly preview (#713).
- Charges and radical dots on labels avoid bonds, and radical ions stay together as one superscript group (#721).
- Python's bond_between(a, b) finds the bond index for an atom pair in either order (#720).
- Python exports accept margin, background and scale, and bounds() measures painted labels and marks without parsing SVG (#719).
- Python can add reaction, resonance, equilibrium and retrosynthesis arrows with condition text (#718).
- Python drawings can move atoms, set their positions, mirror selections and rotate around a chosen point (#717).
- Assigning to a read-only Python Atom or Bond field now names the field and points to Document editing methods (#716).
- Ctrl/Cmd+scroll keeps the current view centred while zooming (#704).
- Shift+scroll moves the canvas horizontally (#703).

- Installation docs now identify the supported release installers and package-manager routes that are not yet available (#406).
- Lone labelled atom radicals are drawn at the label's upper right, alongside charges (#666).
- Predicted NMR shifts use a fifth HOSE sphere, telling a primary amine's ring carbons from those next to a ring nitrogen; the NMR panel keeps just the nmrshiftdb2 licence notice (#682).
- Rings can be oriented by dragging, with Ctrl to resize them (#671).
- Rotate in 3D now transforms only the selected atoms and bonds (#672).
- Typing an element or label on a charged atom now replaces it with the neutral atom, e.g. `O` on O⁻ gives O (#669).
- The bond palette and Style menu offer double dashed (`e`, two dashed lines for a mechanism's electron pair), dashed double (`D`) and bold double (`B`); `Q` makes a quadruple bond, also `order=4` in Python (#668).
- What's New shows the major changes as icon tiles, keeps the rest in a scroll and fits on screen (#691).
- Colour and ring fill menus draw their swatches again, instead of empty boxes (#674).
- Deleting the atom or bond under the cursor returns it to the previous atom, so drawing carries on without moving the mouse (#675).
- The `1` hotkey keeps a chain straight instead of kinking, and `0` closes it into a regular ring (#676).
- Bonds stop short of abbreviation labels (CF3, Ph, MgBr…) instead of running into them (#677).
- Templates have a button of their own below the tools and a link on the welcome card, so the library is easy to find (#679).
- Crown ether templates use the standard drawing, with the oxygens evenly spaced on an inner ring and the CH2CH2 bridges between them (#680).
- Copy and export crop to the drawing plus the margin in Preferences, with no hidden space (#681).
- Structure → Join Fragments (Ctrl/Cmd+J) bonds two selected atoms from different fragments into one structure (#683).
- Text is typed in place on the canvas; Return or clicking away keeps it, Shift+Return adds a line and Esc drops it; Save and autosave keep unfinished edits (#678).

## 2.0.0 (2026-10-22)

- **Drawing styles**: journal presets, editable JSON, true physical size (#473, #625). <!-- icon: palette -->
- **Templates**: 24 heterocycles, macrocycles, ligands and reagents (#474). <!-- icon: hexagons -->
- **Stoichiometry**: amounts from limiting reagent, mmol and equivalents (#486). <!-- icon: table -->
- **NMR panel**: predicted spectra with ¹H and ¹³C JCAMP-DX overlays (#553). <!-- icon: nmr-spectrum -->
- **Find Substructure**: selects every SMILES or SMARTS match (#485). <!-- icon: database -->
- **Drag Erase**: atoms, bonds, arrows and text in one undo step (#487). <!-- icon: bolt -->
- **Python mechanisms**: charges, radicals, partial bonds, brackets and text (#659). <!-- icon: file-import -->
- **Tutorials**: seven new guides from first molecule to journal export (#602–#608). <!-- icon: books -->

- Lists, tables and measurement controls share themed surfaces and focus states.
- Style editing separates bonds, labels, captions and layout at true print scale.
- Format toolbar sets colours, shape fills, fonts and text styles (#621).
- Circled charges ring single +/− signs and save with the drawing (#623).
- Text has its own tool-rail button and the same t shortcut (#622).
- Predicted NMR names quintets, sextets and septets from equivalent neighbours (#574).
- Peptide import accepts N-acetyl and C-terminal amide caps (#572).
- Whole-molecule groups survive ChemDraw CDXML and CDX round trips (#579).
- Themes import and export as versioned JSON files (#475).
- Drawing styles show physical bond length and keep it in ChemDraw (#624).
- Mark Valence Errors can turn off red error colouring (#620).
- Metal complexes use coordination geometry, clear labels and connected bonds (#618).
- Metal ligands keep hydrogens, valence, dative arrows and abbreviations (#616).
- Bonds keep clear of wide labels such as Pt and Fe (#617).
- A labelled C keeps its charge clear and shows its hydrogens (#656).
- η-bound rings count once in formula and mass; centroids stay centred (#619).
- Brackets take a superscript: ‡ for transition states, or a charge (#658).
- MOL NOT atom lists stay exclusions, shown as not N, O (#610).
- Labelled atoms keep charge and isotope; C≡N is no longer HCN (#654).
- NMR and SI lines count abbreviation atoms such as tBu (#611).
- Unreadable library records are named; Python read warns (#584).
- Partial bonds count as half bonds when filling hydrogens (#655).
- Lettered compound numbers (2a, 2b) keep one number across pages (#583).
- Brackets enclose δ marks, charges, radicals and lone pairs (#657).

## 1.9.0 (2026-09-29)

- **Predicted NMR spectrum**: View → NMR Panel shows the ¹³C or ¹H spectrum of the selected molecule, with the molecule in its corner: one stick per set of equivalent atoms, ¹H split first order (s, d, t, q); point at a stick (or press Left and Right) to light its atoms, or at an atom to find its stick (#444, #552). <!-- icon: nmr-spectrum -->
- **Compound numbers**: Arrange → Number Compounds puts a bold number under each molecule; they follow their molecules and renumber in scheme order as you edit, and 2a, 2b keep sharing a number (#504). <!-- icon: list-numbers -->
- The NMR panel copies the prediction as a supporting-information line: "1H NMR (predicted) δ 3.69 (q, 2H), 1.22 (t, 3H)." (#566).
- A molecule RDKit can't read no longer hides the predicted shifts of the others on the page (#575).

## 1.8.0 (2026-09-29)

- **Mass spec for the SI**: copy an HRMS line ("[M+H]+ calcd for C9H9O4 181.0495"), export the isotope pattern as CSV, and list the EI ions to look for (#398, #554). <!-- icon: chart-bar -->
- **Peptides**: File → Import → Peptide Sequence… (and `--peptide`) draws `GFLS`, `Gly-Phe-Leu-Ser` or `H-Gly-D-Phe-OH` with a straight backbone and side chains clear of each N–H (#503, #502, #559, #570). <!-- icon: hexagons -->
- **Screen readers and the keyboard**: every atom, bond, arrow and text can be read and pressed; `G` picks atoms one by one, `>` … `>` draws a curved arrow and Alt+↑/↓ bends it (#536, #541, #549). <!-- icon: sparkles -->
- Arrange → Add Arrow / Add Text After Selection place them without the mouse; Arrange → Flip Curved Arrow turns one over (#549).
- Macrocycles are laid out more cleanly: cyclophane bridges stand clear of their rings (#502).
- The Mass Spec panel's [M] is M⁺• for a neutral molecule, one electron lighter, as the spectrometer sees it (#556).
- An aldehyde's C=O and a chain-end C=C sit toward their neighbour, so the single bond meets the double bond cleanly (#542).
- A drawing opened at launch fills the window instead of opening tiny (#545).
- Arrowhead sizes go out to ChemDraw files and come back, at the size ChemDraw draws them (#538).

## 1.7.0 (2026-09-29)

- **Tidier menus**: new Page, Arrange and Format menus; Copy As and Import submenus (#512). <!-- icon: menu-2 -->
- **Arrows that follow**: a curved arrow drawn on an atom, lone pair or bond lights it up, settles on it and moves with it (#498). <!-- icon: refresh -->
- **Edit in Word and PowerPoint** (Windows): a copied drawing pastes as a Penzene object; double-click it to edit it in Penzene (#229). <!-- icon: file-import -->
- A selected arrow has handles on its ends and at the top of its curve to reshape it; Format → Arrowhead Size (#534).
- Alt+drag from empty space draws a lasso: a freehand loop that selects what it takes in (#499).
- Structure → Look Up on PubChem opens the selection's PubChem page in the browser, by InChIKey (#500).
- Custom colours on atoms, bonds, text and arrows survive saving to ChemDraw files and reopening (#426).
- ChemDraw exports sit inside the page instead of at its top-left corner (#443).
- Reaction SMILES lines in a `.smi` batch file render as schemes, and `--descriptors` marks them `reaction` (#501).
- Copy and paste within Penzene keeps brackets and ring fills (#523).
- The Colour tool is in the Select group, since it paints bonds, arrows and text as well as atoms (#532).
- Tool buttons work with screen readers and other accessibility tools: pressing one picks its tool and opens its group (#535).

## 1.6.0 (2026-09-29)

- **Floating flyouts**: tool flyouts stay open until closed; drag them anywhere and resize them from a corner. <!-- icon: layout-sidebar -->
- **Rotate in 3D**: a Select-flyout tool that turns a molecule out of the page, keeping its stereochemistry. <!-- icon: rotate-3d -->
- Pinch a trackpad to zoom; the canvas menu has Zoom In and Out, and the grid and rulers start on.
- Structure → Align and Distribute → Center on Page centres the selection or the drawing.
- Charges keep off bonds: in the widest gap, or above an atom with one bond (#494, #514).
- Wedge and hash wide ends lie along the bonds beside them, clear of double bonds (#509, #518).
- Ions and molecules from a multi-part SMILES (Na⁺ Cl⁻) are laid out in a row (#516).
- A bond no longer reappears across two labels dragged together (#496).
- A triple bond leaves a gap where a bond in front crosses it.
- A chair fused onto another chair no longer overlaps it.
- Orbitals move with their atom in Arrange Scheme and Align; an off-centre click draws a full-size one.
- Deleting a selection keeps the page size (#492).
- A drawing recovered after a crash opens untitled, so Save can't overwrite another file (#491).
- Opening a moved or deleted file says so, and Open Recent drops it.
- Copy as Reaction SMILES reports an invalid molecule instead of leaving it out.
- Dragging with Predicted NMR Shifts on is smooth again (#476).
- Quitting on macOS no longer crashes.
- `--render` reports a bad `--drawing-style`, `--format`, input or output clearly, and names that differ only by case get their own files (#477, #493).
- Python: `read` of a missing file raises `FileNotFoundError`; an unknown `style` lists the choices.
- Removed: View → Show Implicit Hydrogens (labels always show them) and the Turn Over commands (Shift+Alt+drag still turns).

## 1.5.0 (2026-09-28)

- The nmrshiftdb2 Database License for the built-in NMR shift table is now in the bundled third-party notices, so About → Third-party licenses shows it.
- **Predicted NMR shifts**: View → Predicted NMR Shifts writes each carbon's ¹³C shift, and the ¹H shift of atoms with hydrogens, beside the structure, looked up by HOSE code in data from nmrshiftdb2 (about 2.4 ppm ¹³C and 0.27 ppm ¹H mean error). <!-- icon: atom -->
- Cancelling the structure warning during Cut keeps the drawing, as it does for Copy.
- Copy pastes into Word and PowerPoint as a picture with a plain ⌘V or Ctrl+V (it no longer carries the SMILES as text; Copy as SMILES does), and the copied PNG keeps the drawing inside it on every platform, so pasting it back into Penzene gives the editable structure (not from Office, which re-renders pictures it copies).
- A reaction scheme that wraps onto a new row keeps the link between rows: the last product of one row is the next row's reactant when exported.
- Structure → Invert Stereochemistry turns every wedge into a hash and every hash into a wedge, giving the enantiomer without redrawing it (the selection's molecules, or the whole drawing).
- Copy as SMILES and to_smiles() keep stereo groups: a drawing with &1 or or1 centres is written as CXSMILES (`C[C@H](N)C(=O)O |&1:1|`), one without them as plain SMILES as before.
- **Stereo groups**: Tag a stereocentre abs, &1 or or1 from its right-click menu, as in ChemDraw; drawn beside the centre and kept in MOL V3000 and ChemDraw files, and read from CXSMILES. <!-- icon: atom -->
- Open reads MDL RD files (.rdf): the steps open as one scheme, left to right, with a step's product carrying on as the next step's reactant.
- On Windows, Copy also offers an Enhanced Metafile, so Word and PowerPoint paste a vector picture that stays sharp when scaled.
- Preferences can check structures before export and copy: unassigned stereocentres and valence errors are listed first, with Export Anyway or Cancel.
- The Python API reference gives the version that added each function, class, method and property, and the stability policy spells out that argument names, argument order and return types are stable while repr() strings and exact image bytes are not.
- The question icon in prompts such as "Save changes to this document?" shows on dark themes like Catppuccin Mocha, where it was black on macOS.
- The chair keys (9 and 0) fuse the chair onto the bond, pointing away from the ring, so it no longer overlaps the ring, even on a second bond of the same ring.
- **Isotope patterns**: View → Mass Spec Panel draws the isotope pattern of the selection, or the whole drawing, as a stick spectrum for [M], [M+H]⁺, [M+Na]⁺ or [M−H]⁻, with the m/z of the main peaks. <!-- icon: chart-bar -->

## 1.4.0 (2026-09-28)

- ChemDraw text opens with a ^ only where it keeps a charge raised: Cu²⁺ comes in as Cu2+, not Cu^2+.
- Typing a charged abbreviation such as N3- keeps the group and adds the charge (the azide anion), and the charge is drawn with the label.
- A ChemDraw reagent label without an id no longer deletes the molecules on opening.
- A lone abbreviation in a ChemDraw file (Boc on its own, say) opens as a labelled atom, not as text.

## 1.3.0 (2026-09-27)

- **Orbitals**: s, p, lobe and hybrid orbitals in Shapes, outlined, shaded or with a gradient, in any colour. Right-click to bring one to the front or send it behind the drawing; ChemDraw files keep them. <!-- icon: shapes -->
- **Isotopes**: Type 13C, 18OH or D on an atom (d makes deuterium); drawn ¹³C and kept through SMILES, MOL and ChemDraw files, with the formula (C[13C]H6O, CDCl3) and masses to match. <!-- icon: atom -->
- Charges in text: NH4+, Cu2+ and [Fe(CN)6]3- are set with the charge as a superscript; ^ marks one outright (SO4^2-). ChemDraw files keep counts and charges as sub- and superscripts.
- More abbreviations: COOH, Bu, iBu, OEt, NHBoc, NMe2, SO3H, TIPS, MOM and THP.
- A "no reaction" arrow, crossed through the middle, among the arrow tools; it round-trips with ChemDraw.
- ChemDraw export keeps abbreviations such as Boc and OMe as ChemDraw nicknames, which ChemDraw shows as labels and still knows the chemistry of, instead of drawing them out. ChemDraw nicknames also open as labels.
- Multi-step schemes export every step: Copy as Reaction SMILES gives a line per arrow, and Save As an RD file (.rdf) writes one Rxnfile per arrow. Before, only the first arrow was exported.

## 1.2.0 (2026-09-27)

- **Tool rail**: All the tools in one rail on the left, grouped as Select, Bonds, Rings, Atoms, Arrows and Shapes; a group's tools open beside it, and can be pinned open. The Draw, Chemistry and Figure switch is gone. <!-- icon: layout-sidebar -->
- **White and teal**: The page is white and the window a cool grey, in place of the pale yellow paper; the logo is the teal ring on a white tile, and dark mode is a deeper charcoal. <!-- icon: palette -->
- **Pages**: A drawing can hold several pages, as tabs along the bottom of the window, each with its own undo history; Edit → Move to Page moves a selection between them. View → Grid and View → Rulers measure the drawing at its final size. <!-- icon: layout-bottombar -->
- **SDF export**: Save As an SD file writes each molecule on the page as its own record, ready for a compound library. <!-- icon: database -->
- **Open from Finder and the file manager**: On macOS and Linux, .penz files open in Penzene with a double-click, and MOL, SDF, SMILES, Rxnfile and ChemDraw files offer it under Open With. <!-- icon: file-import -->
- A SMILES file's "SMILES Name" header row is skipped, not read as an unreadable structure.
- Erasing an atom also removes neighbours it leaves with no bonds, as erasing a bond already did, instead of leaving lone methanes behind.
- ChemDraw files keep their label size relative to their bonds, so crowded drawings with small labels don't overlap.
- An arrow with a huge bend, as a damaged file can hold, no longer exhausts memory when drawn.
- Atom numbers no longer sit on the same atom's lone pairs, radicals or δ label.
- Python: `Document.save` replaces a file whole, so a failed save leaves the old one intact, and it refuses image names (use `export()`) rather than writing MOL text into them.
- A ChemDraw text of size 0 no longer saves a drawing Penzene can't reopen, and drawings saved that way open again.
- An SDF file whose first structure has no title opens with that structure.
- Radicals survive export and copying to ChemDraw.
- Saving a drawing opened from an SDF or SMILES library asks where to save it instead of overwriting the library, and Save refuses image names rather than writing MOL text into them.
- Exports and copies no longer cut off atom numbers, lone pairs, δ labels or stereo labels at the edge, and a stereo label sits clear of its atom's number.
- Each running Penzene keeps its own crash-recovery copy, so opening a second one (as Windows does for each double-clicked file) no longer deletes the first one's, even when a later one reuses its process ID.
- View → Fit to Window (Ctrl+0) zooms to the selection when there is one.
- `penzene --render` with one output file draws every structure in an SDF or SMILES file, laid out as Open does, not just the last; a structure it can't read is reported, and the command fails.
- MOL export writes aromatic rings as the drawn single and double bonds; bond type 4 is only for queries, and some programs rejected it.
- Large drawings and pages can be scrolled to in full; the canvas no longer stops 5000 points from the origin.
- Clean keeps aromatic rings' double bonds where they were drawn, and keeps bond colours.
- MOL and ChemDraw files open with aromatic rings' double bonds where the file drew them.
- Drag a structure file onto the window to open it.
- Typing a charged label such as NH3+, O- or Fe3+ sets the element and its charge, not an unknown group.

## 1.1.1 (2026-09-27)

- A .penz file with an unknown element or two bonds between the same atoms is refused, instead of closing Penzene.
- After an erase or an undo, the selection no longer lands on other atoms (where Delete would remove them); opening a file starts with nothing selected.
- The atom tool replaces an abbreviation: clicking Ph with N gives N, where before the Ph stayed.
- A click on a selection that wobbles a pixel no longer nudges it (without an undo step).
- Commands with nothing to do (Remove Explicit Hydrogens with none, Clean on a clean drawing) no longer add an undo step or mark the file unsaved.
- Saving writes a complete copy before replacing the file, so a save that fails part way (a full disk) no longer leaves it cut short; the same goes for autosave.
- A charged formula shows its charge as a superscript (O₄S²⁻ for sulfate), in the status bar and the Properties panel.
- Delete on an attachment point removes it, where before it became a methyl.
- A dashed arrow's head is drawn solid, not with a broken outline.
- Dragging an atom onto another keeps its brackets and its ring's circle setting, where before they lost it.
- Image exports (PNG, SVG, PDF) and descriptor tables replace a file only once they are written in full, so a failed export no longer leaves it cut short.

## 1.1.0 (2026-09-26)

- **Descriptor tables**: File → Export Descriptors… and penzene --descriptors write a CSV with one row per molecule (SMILES, InChIKey, mass, cLogP, TPSA, H-bond donors and acceptors, and more), keeping unreadable structures as rows that say why. <!-- icon: table -->

## 1.0.0 (2026-09-26)

- The .penz format is documented, with a JSON Schema (penzene.readthedocs.io, File formats), and every release's files are tested to keep opening.
- The j hotkey (η⁵-cyclopentadienyl) on a ring that's already there makes that ring Cp⁻, instead of corrupting memory; Python scripts no longer crash now and then as they exit.
- The Drawing, Chemistry and Figures pages of the documentation show the app, in light and dark.
- Template thumbnails are drawn in the theme's ink, so they show on dark panels, and they're sharper.
- Bold bonds join without a notch where they meet other bonds, on screen and in exports.
- Copy as SMILES gives nothing, rather than SMILES other programs can't read, for impossible structures such as a hydrogen with four bonds.

## 0.9.0 (2026-09-26)

- **Lab notebook look**: warm paper and teal controls, with tools grouped into Draw, Chemistry and Figure. <!-- icon: palette -->
- **Welcome**: an empty page offers examples (aspirin, a reaction scheme, a mechanism) and links to the keys and documentation. <!-- icon: sparkles -->
- **Documentation**: a full guide online at penzene.readthedocs.io, in light and dark. <!-- icon: book-2 -->
- **Updates**: Help → Check for Updates, and an optional weekly check (off unless you turn it on). <!-- icon: refresh -->
- **Sharp copies**: Copy puts a vector PDF on the clipboard for Word, PowerPoint and Keynote, and every PDF carries the drawing, so it opens or pastes back editable. <!-- icon: file-type-pdf -->
- **ChemDraw files everywhere**: binary .cdx opens and saves on Windows too, and keeps arrows and text. <!-- icon: file-import -->
- The logo is drawn in the same teal on warm paper as the app.
- Large drawings stay quick: drawing and chemistry now scale linearly (a 2000-atom page edits in about 17 ms).
- Preferences → Language, and the groundwork for translations (see Contributing to add one).
- Accessibility: Tab reaches every tool, with a visible focus ring and names for screen readers; arrow keys move around the periodic table; the hotspot is announced; every theme meets WCAG contrast.
- The What's New window highlights main additions with icons and lists smaller changes below.
- ChemDraw files: plain lines are no longer imported twice; lone pairs come through.
- The colour tool offers the CPK atom colours; click its swatch to pick one, then click atoms and bonds.
- Python: type stubs for editors and type checkers, and a written stability policy (semantic versioning, one minor release of deprecation warnings before anything is removed).
- Python: save() writes ChemDraw .cdxml and .cdx too.
- Arrow heads sit evenly on tightly curved arrows, and half heads (fishhook, equilibrium) are clean at the base.
- A dashed ellipse joins the Figure tools, which now pair each solid shape with its dashed version.
- A round handle above a selection rotates it; hold Shift for 15° steps, or Ctrl to land it square to the page or at 45°.
- The downloads build RDKit without its ChemDraw library (which contains MPL-1.0 code), so everything they ship is GPL-compatible; Penzene reads and writes ChemDraw files with its own copy.

## 0.8.0 (2026-09-25)

- **Template library**: amino acids, sugars, nucleobases, scaffolds, and your own (View → Templates). <!-- icon: books -->
- **Projections**: Haworth, Fischer and Newman drawings; Haworth and Fischer give the right stereo. <!-- icon: hexagons -->
- **Rotate in 3D**: Shift+Alt+drag turns a structure out of the page and keeps its stereo. <!-- icon: rotate-3d -->
- **Interactions and transition states**: dotted H-bonds and dashed forming or breaking bonds. <!-- icon: line-dashed -->
- **Arrange Scheme**: lines a reaction scheme up, with reagents centred over their arrows. <!-- icon: layout-distribute-horizontal -->
- Lone pairs, radicals, δ+ and δ−, and brackets with a subscript.
- Lines, boxes, rounded boxes and ellipses.
- Stretch and squash with handles; Structure → Transform.
- R-groups (R1, R2…) and generic atoms (X, Ar); attachment points and η-bonded rings.
- Atom Properties; bring a bond to the front so crossings show a gap.
- Arrow keys nudge a selection; Space and Enter move between the hotspot and its molecule.

## 0.7.0 (2026-09-24)

- Exported SVG and PNG reopen as editable drawings.
- Reactions: copy as reaction SMILES, open and save .rxn.
- Multi-record SDF, .smi and .inchi files open as a grid; MOL V3000; paste InChI.
- Save as ChemDraw CDXML (and CDX); paste from ChemDraw.
- Export scale and margin; page mode (A4, Letter, journal columns); printing.

## 0.6.0 (2026-09-24)

- Stereo labels: CIP (R)/(S) and (E)/(Z).
- Check Structure explains valence, stereo and label problems.
- Properties panel: cLogP, TPSA, H-bond donors and acceptors, rotatable bonds, Lipinski, Veber.
- Carbon and hydrogen display options; add or remove explicit hydrogens.
- Aromatic circles; atom numbers and reaction atom-map numbers.
- X and R on an atom, and free-text atom labels.
- Name to structure and structure to name via PubChem (online, on request).
- The version in the window title; `pip install penzene` from PyPI.

## 0.5.0 (2026-09-24)

- Preferences; recent files, autosave and crash recovery.
- Right-click menus; flip, align and distribute; colour atoms, bonds and text.
- Drag an atom onto another to merge; drag to size rings.
- Per-style bond lengths; fixes to Clean and to CDXML import.

## 0.4.0 (2026-09-24)

- The Python package: `import penzene`, with wheels for macOS, Linux and Windows.
- `penzene --render` for batch figures from the command line.

## 0.3.0 (2026-09-24)

- ACS, RSC and JDP drawing styles; ring fill; dark mode and Catppuccin themes.
- A new tool palette with a periodic-table picker.

## 0.2.0 (2026-09-24)

- Reaction arrows and text; abbreviations (Me, Ph, Boc…).
- Formula and molecular weight; InChI and InChIKey; CDXML import.
- Windows installer and an Intel Mac build.

## 0.1.0 (2026-09-23)

- The first release: draw with bonds, chains, rings and keyboard shortcuts; undo and redo.
- MOL, SDF, SMILES and .penz; Clean; implicit hydrogens.
- SVG, PNG and PDF export; copy as image, MOL and SMILES.
