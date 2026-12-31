# Containers: an item that holds items

A container is an item like any other, and what is put into it is still itself: the same object with its identifier, its
state, its upgrades and its story, whose parent is the container and not the person who carries it. A container says what it
takes, never which items exist; an item never knows the containers. A new container of a module takes every item that fits
the day it is added, and a new item fits every container that takes its kind.

Until 1.7.0 a filled container was an item of its own: `af_medusa` put into `lead_box` destroyed both and made one item of the
section `af_medusa_lead_box`, so every pair needed a section. Those sections still exist in the game and in mods; what the
game makes of them is in [Fused items](#fused-items).

## The section of a container

| Key | Meaning | Without it |
|---|---|---|
| `holds` | what may lie inside: words by commas ([Words](#words)) | the item is no container |
| `holds_not` | words that do not, stronger than `holds` | nothing |
| `holds_count` | how many items lie inside at once | 1 |
| `holds_weight` | the weight of all that lies inside, kg | no limit |
| `holds_size` | the largest item, cells of the grid: `2, 3` | no limit |
| `holds_worn` | on the belt what lies inside works as if it hung there itself | `false` |
| `holds_look` | the section whose icon and model the container has while something lies inside | its own |
| `antirad` | added to the radiation of everything inside, so a negative one shields (the game's own key) | 0 |

The place of the picture of what lies inside over the icon of the container is the container's `1icon_layer_x`,
`1icon_layer_y` and `1icon_layer_scale`, as the game's icons have it.

The keys lie in the section of the item. For an item whose section belongs to somebody else they lie in
`dead_air_x64_af_container.ltx`, in a section with the item's name; the item's own section is asked first, key by key.
A section of the registry named there (`source_file`, `source_section`: `plugins\itms_manager.ltx [art_containers]`, where mods
have always registered theirs) or in `[artefact_containers_extra]` with no `holds` anywhere holds one artefact and works on the
belt, as it always did.

### Words

`all`; the kind of an item; the name of a section; a word an item gives itself with `stored_as = sample, jar`.

| Kind | Items |
|---|---|
| `artefact` | the artefacts, without the sections of `plugins\itms_manager.ltx [not_artefact]` |
| `weapon`, `knife`, `ammo`, `grenade`, `addon` | by the class of the item |
| `outfit`, `helmet`, `backpack` | by the class of the item |
| `food`, `medicine` | eatables, told apart as the filters of the inventory tell them |
| `detector`, `container` | by the class; an item with `holds` |
| `misc` | every other item |

A container lies in another only where `holds` says `container`, or its section by name; `all` does not take one. An item never
lies in itself, through others either, and four containers in one another are the most.

## What holds everywhere

- **Weight and price** of a container are its own and those of all that lies inside.
- **Whoever takes the container takes what lies inside**: thrown away, picked up, sold, put into a box, left with a body,
  carried to another level, gone offline and back. Released, it releases what lies inside.
- **Nothing inside is lost by a change of rules.** An item whose kind or size its container takes no more, that is one too many,
  or whose container is no container any more, is given to whoever holds the container. The weight is not asked: an item may
  have grown heavier inside.
- **What lies inside sleeps** as in a rucksack: it is not drawn and has no body. Ammunition in a container loads no weapon until
  it is taken out.
- **A saved game** keeps an item inside as every item with a parent is kept: by the record of the item itself. Nothing is added
  to the format.
- **Radiation** of an item inside is `clamp(own + antirad, 0, 1)`; what is left works on the carrier.
- **The belt** takes a container with `holds_worn` while something lies inside that the belt would take, and gives the effects of
  what lies inside with the shield applied. Emptied, it goes to the rucksack.

## Who has the item

`db.actor:object("af_medusa")`, and everything that takes, removes or hands over an item by its section, looks in this order:

1. the rucksack;
2. the containers in the rucksack;
3. the belt and the slots;
4. the containers on the belt.

Of the containers of one step an empty one is found before a filled one, which is asked for by what lies in it. A quick slot
counts and uses what lies in the containers too, in the same order. A mod that wants nobody to look inside says
`quest_visible = false` in `[artefact_containers]` of `dead_air_x64_af_container.ltx`.

The one found is the item itself. Given away, transferred or released it leaves its container, and the container stays with its
owner; nothing has to be emptied first. A counter (`xr_conditions.actor_has_item_count`, those of `[counters]`) counts all four.
`iterate_inventory` goes over what is carried directly, as it did, and says nothing of what lies inside: a script that moves
everything a person has must not take a container apart. `iterate_belt`, `is_on_belt` and `item_on_belt` speak in the same way of
what hangs there itself.

## Scripts

| Call of a game object | Answer |
|---|---|
| `is_container()` | the item holds others |
| `can_hold(item)` | the item would go in now: the kind, the count, the weight, the size |
| `put_inside(item)` | puts it in from wherever the same owner has it; `false` when it does not fit |
| `take_out(item)` | gives it to whoever holds the container; `false` when it does not lie inside |
| `iterate_contents(function(item) ... end)` | goes over what lies inside; `true` from the function ends it |
| `contents_count()` | how many items lie inside |
| `container()` | the container an item lies in, or `nil` |

`put_inside` and `take_out` move the item with the events of the level: `contents_count` and `container` see it at the next
update, while `can_hold` and a second `put_inside` know it at once.

`alife():create(section, position, level_vertex, game_vertex, container_id)` makes an item inside a container, on the level or off
it; one the container does not take goes to whoever holds the container. `item_container.is_container(section)` and
`item_container.fits(container_section, item_section)` answer for sections, with no object at hand.
`item_container.register(section)` makes a section a container of one artefact that works on the belt, as a line of the game's
registry does; it is said again every time the game starts.

`itms_manager.container_add`, `container_remove`, `container_fill` and the two menu functions keep their names and arguments and do
the same over the container itself.

## Fused items

A section `<item>_<container>`, where the second is a container and the first fits it, is the pair written as one item. The lists of
loot, trade and stashes of the game and of mods name such sections, `alife():create` is called with them, and saved games hold them.
Whatever makes one, the simulation takes it apart before anybody sees it: at the next update after it was made (a script that has
just made it still sets its fields first), and at the start for those of a saved game, on every level. The container is made where
the pair was - with the same parent, on the same place of the belt - and the item inside it with the state the pair had, its weight
less the container's. Both are new objects: the identifier of the pair names nobody afterwards, its story and its name go to the
item.

`object("af_medusa_lead_box")` finds a container with that item inside.

## The interface

- The menu of a container has Open, and Put into... on an item that fits a container of the same owner. An item dragged onto a
  container goes in.
- The window has what lies inside and what fits from the rucksack, and moves an item with one press either way. A container of one
  item swaps it, and one that hangs on the belt is back there with the new item when the belt takes it.
- The cell shows the container (`holds_look` while filled) with the picture of what lies inside; the details and the comparison are
  those of what lies inside, with the shield counted, under the name of both.
- The filters and the sorting have a container where they have what it is made for.

## Proof

`GrizzlyTests containers`: the kinds and the words, the limits, a section a script registers, the name of a pair, what the item
and the container get of a pair, who holds what in the simulation and in a saved game written and read, the order of the search,
the weight, the price and the belt of a filled container.

What needs a level is on the stand, `tools\qa\water\af_container.lua`: an item goes in and out, is found and handed over in the
four steps, works on the belt behind the shield, a pair comes apart, and all of it is there after a save and a load.
