# Legacy Ground Truth

**Status: living research document, begun December 25, 2026.** It is the
companion of `network-ground-truth.md` and `trade-ground-truth.md` for a third
subject: how an item comes to be one that the game no longer makes, what a
stash reply shows of that, and what the reference data knows. The legacy
filters (#835) rest on it, and it holds the results of their research (#844).
When a claim here falls, what cites it falls with it.

A *legacy item* is one acquired in an older version of Path of Exile that
cannot be created in the current one (the maintainer's definition, December
24, 2026). Path of Exile 1 only; Path of Exile 2 is out of the filters for now
(ruled on #835).

Rules of this document (the same as the other two ledgers'):

- **Claims are numbered L1, L2, … and never renumbered.**
- Every claim carries a **source tag** and a **confidence**. Better evidence
  upgrades the claim in place; history stays in git.
- A claim states what the evidence shows and no more. That a patch note is
  silent is a claim about the note, not about the game.
- Open questions live here too, marked as such, and are not acted on as if
  answered.
- Grinding Gear Games' (GGG's) own text is quoted verbatim, with the number of
  the forum thread it is in: `GGG 3985332` is
  <https://www.pathofexile.com/forum/view-thread/3985332>.

What this document does not repeat: the rules the application applies
(`docs/user/searching.md`, "Legacy items"), and the dataset's format, its
sources and what each release does to it (`tools/legacy_dataset/README.md`).

| Tag | Meaning |
|---|---|
| GGG | GGG's own words in its forum: patch notes, news, the development manifesto, staff posts |
| REPLY | A real reply of the stash API: the repository's sample and scenes, and one account's store ("the store"), exported on December 24, 2026: 51,522 items, 43,052 of them in Standard and going back to 3.10. Of it only the scenes cut from it are in the repository |
| REPOE | The RePoE export, version 3.30.0.9.2, read December 24, 2026; what the game's data files hold |
| POB | Path of Building Community's unique items, at the commit in `data/legacy/pathofbuilding/REVISION` |
| COMMUNITY | The PoE Wiki, or a mirror of it: read to cross-check only, nothing copied |
| INFER | A conclusion from other claims, which it names |

Confidence: **Confirmed** (GGG's own text, or seen directly in replies or
data), **High** (strong but indirect), **Provisional** (would like better
evidence).

How the patch notes were read: all 1,274 threads of the patch notes forum,
0.9.1 to 3.30.0f, were searched by keyword for statements about existing items
and about what can no longer be made. Outside the unique item sections the
statements were read one by one; a change told in other words was missed.

---

## Claims ledger

### How an old item stays different

**L1. An item stores the result of each roll; a modifier's range is read only
when the item is rolled or rerolled.** [GGG 789062, staff post of February 9,
2014 — Confirmed]
"When a mod is rolled, the result is stored in the item. The maximum and
minimum values are never used except for the initial roll and any subsequent
rerolls (Blessed Orb, Divine Orb, etc)." The same post names the other two
ways a legacy item comes about: a modifier added to or removed from a unique,
and "if we stop an item dropping entirely, any existing copies of that item
are essentially "legacied" too, regardless of the item's type".

**L2. A Divine Orb changes numbers, never lines.** [GGG 3079973 (3.14.0) —
Confirmed]
"Divine Orbs cannot be used to change base types or add and remove modifiers.
Numerical changes to existing modifiers can be updated using a Divine Orb." So
an old unique that was divined has today's values on its old lines, and has to
be judged line by line (ruled on #842). GGG says so when it makes an
exception: on The Taming a Divine Orb removes two lines (3531661, 3.25.0).

**L3. A change to a base type's own numbers reaches every item of it; a change
to its implicit does not.** [GGG — Confirmed for the versions quoted]

- 3.25.0 (3531661), Apex Cleaver: "The base damage change affects existing
  items, but the Implicit change does not."
- 3.7.0 (2513456), attack speed and damage of nine staves: "These changes
  affect all existing versions of these basetypes, though they will not affect
  the mods those items currently have."
- 3.0.0 (1930316), base armour, evasion and energy shield: "These changes will
  not apply to existing modifiers but will apply to existing base types."

So an old base shows in its implicit and not in its damage, attack speed or
defences, which is why #839 was closed unbuilt. An implicit whose range moved
keeps its old value until a Blessed Orb is used: "Existing versions will be
changed to these values if a Blessed Orb is used" (2333648, 3.6.0, Two-Toned
Boots). Not settled: the defences of items from before 3.16.0 (Q1).

**L4. What a stat does, or is called, changes on every item at once.** [GGG
1667259 (2.3.0) — Confirmed; REPLY — Confirmed for one stat]
Of chaos conversion: it "is a system change rather than just a change to those
items. As such the items affected will not have legacy versions with old
values." A reworded stat is reworded on the items there are: one Gold Ring in
the sample reads `9% increased Rarity of Items found` in an older capture and
`+9% to Item Rarity` in a newer one. So text that reads old is no evidence
where the reply is older than the wording, and no retired *wording* can be
looked for in a fresh one.

**L5. A converted item can keep an old number on a current stat.** [GGG
3186390 (3.16.0) — Confirmed]
Dodge became spell suppression on the items there were. Darkray Vectors:
"Existing items instead have 2% chance to Suppress Spell Damage per Frenzy
Charge, and cannot be updated with a Divine Orb." Helmet enchantments of
reduced reservation: "Existing items will instead have twice the previous
reduced reservation value (generally lower than the new values)."

**L6. GGG says for most changes what becomes of the items there are, in set
phrases.** [GGG — Confirmed]

| What the note says | What an old item shows |
|---|---|
| "does not affect existing items", "Existing versions are unaffected" | the old lines, for good |
| "Existing versions can be updated with a Divine Orb" (Blessed Orb for an implicit) | the old value, until the orb is used |
| "This change affects existing items" | nothing old |
| "affects existing items, but the level will display incorrectly unless a Divine Orb is used" | the old text on an item that works as today's: not legacy |
| "will be converted to", "have been replaced with" | nothing old, but see L5 |
| "will be deleted upon logging in" | no item |
| "can no longer be obtained", "can no longer roll" | the item or line as it was, unless the note also converts or deletes it |

Older notes (1.1.0, 2.6.0, 3.0.0) state the rule once, as the heading of a
block of changes: "The following changes CANNOT be obtained by rerolling the
item's mods with a Divine Orb and will only appear on new versions of these
items:" (1930316). A unique's own line in those notes does not carry it.

**L7. The patch notes do not say what a league leaves behind when it is not
kept.** [GGG — Confirmed]
The 3.22.0 notes (3409617) do not say that Crucible trees can no longer be
made, and the 3.23.0 notes (3451455) say of the end of the Labyrinth's
enchantments only that the Divine Font "is now a gem crafting device". The
statement is in a news post, where there is one: "Will the Crucible League go
Core?" (3408442) says "all your items with Crucible trees will move with you
to Standard". So a search of the notes alone cannot give a complete list of
retired mechanics.

**L8. No item is older than version 0.9.3.** [GGG 11457 — Confirmed]
"This patch will destroy all existing characters and items."

**L9. A relic unique holds old values by design.** [GGG 1839765 (2.6.0) —
Confirmed]
A relic is "a special alternate-frame version of an iconic unique item from
Path of Exile's history, restored to its original balance values". An old
value on a foil unique therefore does not say when it was made.

**L10. Only an item in a permanent league can be a legacy item.** [INFER from
the definition — High]
A challenge league begins empty, so what is in it was made in the version that
is running. An item in Standard, Hardcore or their Solo Self-Found and
Ruthless forms can be of any age.

### What a reply shows

**L11. A reply never says that an item is old, nor which modifier a line is.**
[REPLY — Confirmed]
A line is a text with its values and flags (`crafted`, `fractured`). There is
no modifier id, tier, range or date, and an unidentified item has no lines at
all: seven fractured rares of the store carry the flag alone. The exception is a crucible tree, whose
nodes name their modifiers. Every rule but those for a field of its own (L22)
is therefore a comparison of text with reference data.

**L12. Modifiers of one stat arrive as one line with their sum, unless their
flags differ.** [REPLY — Confirmed that lines with different flags stay apart;
REPLY and REPOE — High that the others are summed]
Every rare item of the store that repeats a line (about 45) has one of the two
crafted or fractured and the other not; `stash-legacy-two-life-lines.json` has
"+24 to maximum Life" beside a crafted "+70 to maximum Life". Items of the
league running in December 2026 have single lines that no one modifier gives:
"44% increased Stun and Block Recovery" on boots, where the highest row is 34,
and "130% increased Armour" on a shield, where it is 110. A plain modifier and
a hybrid one add up to each. So a bound on a value is a bound on the sum of
what the modifiers of the same flags can give together, not on one row.

**L13. A magic item's name names its affixes; a rare item's does not.** [REPLY —
Confirmed]
The `typeLine` of a magic item is prefix, base type and suffix. Affix names are
not unique: a retired tier often shares its name with the row that replaced it
(REPOE).

**L14. The map series in an icon's address says what picture a map had, not
that it is old.** [REPLY, GGG 3916883 — Confirmed]
Since 3.28 the maps of earlier versions in permanent leagues are "converted to
the new map items". Their `baseType` is `Map (Tier N)` as a new map's is, and
only the icon keeps the old series (`mn`). Of 17,852 maps in the store, 531 are
of series 24, the newest. Ruled on #837: old map series do not count as legacy.

### What the reference data knows

**L15. RePoE describes the game as it is and does not mark what was retired.**
[REPOE — Confirmed]
`release_state` is `legacy` on 9 base items: five quivers, the Eternal Orb, the
Imprint, one support gem and one divination card. Perandus Coins and old
scarabs read `released`. A base has its implicit of today and no former one. A
retired modifier keeps its row; a modifier whose range was changed in place
leaves no trace of the old range.

**L16. A spawn weight proves nothing in either direction.** [REPOE — Confirmed]
Modifiers that can be had today without a weight: those of Essences, the
temple of Atzoatl, Elevated modifiers (all 247 rows) and beast aspects. Modifiers of
a closed source that keep one: Haunted (`necropolis_*` tags). Elevated and
Atzoatl modifiers are told by their affix name alone.

**L17. About half of the retired affixes cannot be seen on an item.** [REPOE —
High; a comparison of text and ranges across all item classes]
Of the 7,999 prefix and suffix rows of equipment, flasks and jewels, 6,183 have
a source that is open, 1,783 have none and 33 are unsettled. The 52 rows of the
Sentinel league's recombinators are counted among the 1,783, which is not
settled either (Q4). Of the 1,783:

| What an item shows | Rows |
|---|---|
| a line no open row gives | 398 |
| the line of an open row, with a range that reaches outside every open one | 413 |
| the line of an open row, inside its range | 972 |

The last group is a bound on every rule for rare and magic items (#845).
The second group is an upper limit: it compares row with row, and a value beyond
every open row can still be the sum of two (L12).
Compared per item class the first two groups would grow.

**L18. Every RePoE row of generation type `enchantment` is a Labyrinth
enchantment.** [REPOE — Confirmed]
There are 1,635. The other enchantments have generation types of their own or
are among the `unique` rows. The text of 62 of them carries the game's markup
(`[EnchantmentOfBladesOnHit::1|Word of Blades]`); the reply shows the part
after the bar.

**L19. Path of Building has the former forms of uniques, by version, and not
what became of the copies.** [POB — Confirmed]
745 of 1,318 uniques have at least one form named "Pre x.y.z". Whether old
copies kept the form is in the patch note alone (L6). What else its lists leave
out is in `tools/legacy_dataset/README.md`, "What it does not hold, and cannot
say".

### What can still be made

**L20. The sources of a modifier today, and where RePoE has them.** [REPOE,
GGG 3913392, 3985332, 4013680 — High]

| Source | Where RePoE has it |
|---|---|
| Drops, basic currency, influence | `mods.json`: the item's own domain, with a weight on a tag of the base or its influence |
| Essences | `essences.json`, by item class |
| Fossils, Delve | domain `delve`; 83 rows of domain `item`, by affix name (`Subterranean`, `of the Underground`) |
| Crafting bench | `crafting_bench_options.json`: 748 rows; the other 869 `crafted` rows are off the bench |
| Veiled | domain `unveiled` |
| Temple of Atzoatl | affix name (`Topotante's`, `of Tacati`, …); no item classes |
| Elevated | affix name |
| Beast aspects | id `Grants…AspectCrafted` |
| Corruption | generation type `corrupted`, with a weight |
| Infamous Mercenaries | domain `mercenary`, 28 rows, with a weight |
| Eldritch implicits | generation types of their own |
| Synthesis implicits | id `SynthesisImplicit…`; which item can have which is in no file |
| Reflecting Mist | the inverted rows have ids that end in `Inverted`; the enhanced values are in no row |

Two of them limit what a rule can conclude:

- **A recombinator carries a modifier to another base.** GGG's 3.30 questions
  and answers (4013527): "recombinated items can only retain one non-rollable
  modifier". So a line its own base cannot roll is no proof; the test is made
  for the item class.
- **A Reflecting Mist makes values outside every range.** It gives "a Ring or
  Amulet with randomly enhanced or inverted modifier values" (3531661,
  3.25.0). A mirrored ring or amulet is left out of any test of values until
  the multiplier is known (Q3).

**L21. A note's "can no longer roll" does not mean that the line can no longer
be had.** [GGG, REPOE — Confirmed]
It says that a modifier left the ordinary pool of a kind of item. Checked
against RePoE, an Essence, the bench, a fossil or a corruption often still
gives the same line to the same kind: spell damage and cast speed on daggers
and warstaves (3.8.0) are the largest case. Each retired modifier is therefore
checked before it is listed (`tools/legacy_dataset/README.md`, "Retired
modifiers").

### What a retired mechanic or item type left

**L22. Mechanics that ended and left a field or a line of their own.** [GGG,
as given; REPLY — Confirmed where a scene is named]

| What | Ended | GGG's statement | In a reply |
|---|---|---|---|
| Labyrinth enchantments | 3.23.0 | none on the items (L7) | `stash-legacy-enchanted-helmet-and-boots.json`, `-enchanted-gloves.json` |
| Crucible trees | 3.22.0 | "will move with you to Standard" (3408442) | `stash-legacy-crucible-maul.json` |
| Scourged items | 3.17.0 | the league is not core (3227346); none on the items | `stash-legacy-scourged-helmet.json` |
| Incubated items | 3.29.0 | "Existing Incubators and Incubated items in Standard Leagues are unaffected by this change" (3985332) | `stash-legacy-enchanted-gloves.json`, the ring |
| Harvest's flask enchantments | 3.28.0 | "Existing items with these Enchantments are unaffected" (3913392) | none seen |
| Infamous modifiers | not ended: Mercenaries of Trarthus are core since 3.29.0 (3985332). 3.30.0 closed one source, the Afarud Rogue Exiles (4013680) | "Existing items with the modifiers will be maintained on standard" (3867394) | not legacy |
| Runes of Settlers | not ended: weapons can still be given one | loose runes deleted; "Runecrafts on existing items will remain" (3787069) | not legacy |

An incubator kept from before 3.29.0 still works, so an incubated item is one
that needs an old item, not always an old item itself.

**L23. Most retired item types were converted or deleted, so few can be in a
stash.** [GGG — Confirmed]

| Still in a stash | Gone from every stash |
|---|---|
| Incubators; old Talisman base types (3985332) | All scarabs, converted to Threads (4013680) |
| Awakened Support Gems but Empower, Enlighten and Enhance; Cartographer's Chisels (3913392) | Sextants, converted (3496784) |
| Engineer's Orbs, Harbinger's Orbs, Orbs of Horizons, Scouting Reports, with no function (3913392) | Mortal Fragments, converted (4013680) |
| Orbs of Binding; Sacrifice Fragments and nine Vials, with no function (4013680) | Silver Coins and itemised Prophecies, deleted (3229187) |
| Carved, Engraved and Imbued Wands (3869068) | Alternate quality gems: they "now have the base Quality effect" (3451455) |
| Sixteen Experimented base types (3451455); the Mechalarm Belt (3496784) | Grafts, deleted (3913392) |
| The quivers of before 3.17.0 (3229187), under names that new quivers have | |
| Perandus Coins (3186390) | |
| Medium Cluster Jewels of the aura and curse types (3186390) | |
| Leaguestones, with no function; Reliquary Keys (1904365); Eternal Orbs (1302066) | |
| Bestiary Orbs of the Bestiary league, with no function (2142177) | |

Itemised corpses are not in the table. GGG said of Affliction's that they
"won't be obtainable in the next league" (3495841), but 3.28.0 added a scarab
whose Ritual offers a "Rare Itemised Corpse monster" in the Favour window
(3913392), so the item type came back.

The list the application uses, each entry with its source, is
`data/legacy/curated.json`. This table is the shape of it, not a second copy.

### Two states that were in doubt

The wiki lists non-unique Synthesised items and fractured uniques as no longer
obtainable. Each has a flag in the reply, so each would be a cheap and certain
kind if that held (#844).

**L24. A non-unique Synthesised item can be made in one way only: by corrupting
a Synthesis unique.** [GGG 3985332 (3.29.0) — Confirmed]
"Non-Unique Synthesised Items can no longer be obtained, except through
Corrupting Synthesis Unique Items to be Rare items." The notes of the same
version remove the Harvest craft that synthesised an item, and speak of
"existing Synthesised Items in Standard leagues". Nothing in the notes from
3.29.0 to 3.30.0f takes this back. So, of items with `synthesised`:

| Item | Can be made today |
|---|---|
| unique | yes |
| normal or magic | no |
| rare, not corrupted | no |
| rare, corrupted | yes, on the base type of a Synthesis unique |

The first three rows are certain from the flag, the rarity and `corrupted`. The
last is legacy only where the base type is no Synthesis unique's, and that
needs a list of those uniques. No source gives one: Path of Building marks 14
uniques `League: Synthesis`, a flask among them. Eleven of the 14 were seen
synthesised in the store: the five *Circle of* rings, Garb of the Ephemeral,
Mask of the Tribunal, Nebulis, Offering to the Serpent, Perepiteia and Storm's
Gift.

The store has 90 items in Standard of the two middle rows (2 normal, 1 magic,
87 rare) and one corrupted rare.

**L25. A fractured unique cannot be made today, as far as any source shows.**
[GGG 2627574 (3.8.0), REPOE, REPLY — High; no GGG text says it outright]

- **Where they came from.** Some uniques dropped fractured in the Synthesis
  league, 3.6 [COMMUNITY]. When the league's uniques came back on the unique
  maps of 3.8.0, GGG wrote: "Note, you cannot obtain Fractured items".
- **The uniques themselves.** The store holds 143 copies of the eleven
  Synthesis uniques of L24, one of them of the league running in December 2026.
  None is fractured, nor has a fractured line, and neither has any other
  unique in the store.
- **What fractures an item now takes no unique.** The Fracturing Orb's own text
  is "Fracture a random modifier on a rare item with at least 4 modifiers"
  [REPOE]. A Fractured Fossil works through a resonator, and those take normal
  or rare items [REPOE]. The beastcraft is for "a Rare Talisman" (3985332).
  What drops fractured is named as magic or rare wherever a note gives
  a rarity.

**They exist.** The store has none, but two real ones were seen in Standard on
2026-12-25: a Circle of Regret whose Intelligence is fractured, and a
corrupted Perepiteia whose "+1 to Level of Socketed Lightning Gems" is. As on a
fractured rare, `fractured` is on the item and on the one line. Path of
Building marks a line of the five *Circle of* rings and of Garb of the
Ephemeral as fractured, in its form of today, and no line of Perepiteia. The
copies in the store have the same lines without the flag, so the mark
describes old copies, not all of them, and is no evidence that a fractured
one still drops.

So an item with `rarity` `Unique` and `fractured` is legacy, as far as any
source shows.

---

## Open questions

- **Q1. What did 3.16.0 do to the defences of the items there were?** Base
  types are since "generated with a random 0-15% (on average) higher base
  defence, as an inbuilt property" (3186390), and base energy shield rose by
  5% on average. The notes do not say what an older item has. It would take real armour
  known to be from before 3.16.0.
- **Q2. Which Synthesis implicit can be on which item?** No file of RePoE says.
  Without it a Synthesised item's implicit cannot be judged.
- **Q3. The multiplier of a Reflecting Mist.** In no row of RePoE.
- **Q4. The 33 affix rows with no known source:** 26 named for the Breachlords
  and 7 of the Warbands. Beside them, 51 `unveiled` rows without a weight are
  counted as open, which was not confirmed. The 52 `RecombinatorSpecial…` rows
  (`Sentinel's`, `of the Sentinel`) are counted as closed; no source found says
  whether the recombinator of today can add them.
- **Q5. Which of the uniques changed in 1.1.0, 2.6.0 and 3.0.0 kept their old
  form?** The headings those notes put over a block of changes (L6) were not
  gone through unique by unique.
- **Q6. What did Heist's enchantments and the Cursed Ducats of 3.29 leave?**
  Neither was looked at.
- **Q7. What does the reply of a fractured unique look like?** Settled
  2026-12-25: two real ones were seen (L25). They have the flags a fractured
  rare has.

---

## Related

- `tools/legacy_dataset/README.md` — the dataset: sources, licences, format,
  refresh, and the retired modifiers that were left out and why.
- `tests/fixtures/scenes/README.md` — the real legacy items, and what each
  shows; `tests/tst_legacyscenes.cpp` holds the rules to them.
- `docs/user/searching.md`, "Legacy items" — each kind the filter finds, and
  what it cannot.
- #835 — the filters, piece by piece, and the rulings.
