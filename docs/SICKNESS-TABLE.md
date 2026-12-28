# Sickness and food tables

Approved by the user on 2026-12-28 (open points: all accepted). Item names are the exact in-game English names;
every item listed has a known inventory GUID.
Sources: game8 (machine and resource pages), horizon.fandom.com, powerpyx.
Rarity colors: white = Common, green = Uncommon, blue = Rare, purple = Very Rare,
orange = Legendary.

Post-endgame rule: only machines, animals and humans that come back after the
story. Excluded: Specter, Specter Prime, Horus (story only), Tallneck and
Stingspawn (no drops), Greenshine and Brimshine (fixed map nodes, never respawn).
Arena counts as renewable (Corruptor, Grimhorn fights can be repeated).

## 1. How a disease starts

| Setting (.ini) | Default | Meaning |
|---|---|---|
| RollEveryMinutes | 5 | one roll every 5 min of play, only when not sick |
| ChanceTier1 | 5 % | Metal Shards diseases, with hunger full |
| ChanceTier2 | 3 % | green diseases |
| ChanceTier3 | 2 % | blue diseases |
| ChanceTier4 | 1 % | purple diseases |
| HungerCoefficient | 1.05 | chance × 1.05 per missing hunger block |

Roll order: tier 4 first, then 3, 2, 1. Only one disease at a time. The disease
inside the tier is picked at random (all equally likely).

## 2. How the bar behaves

| Setting (.ini) | Default |
|---|---|
| StartSickness (when a disease starts) | 10 % |
| SecondsToFull, tier 1 / 2 / 3 / 4 | 2 h / 3 h / 4 h / 6 h of play (harder cures give more time to farm) |
| Colors | blocks 1–3 yellow, 4–7 purple, 8–10 red |
| Debuffs | same as hunger, by sickness level (max health cap, health drain) |
| Last block | health held at 1 HP; at 100 % the game's Kill |
| Cured | bar reaches 0 → disease gone, bar hidden |
| Start delay, focus pause, loading pause, per-save storage | same as hunger |

## 3. Medicine doses (same tap/hold as food)

Tap cycles: Food Low → Food Mid → Food High → Medicine Low → Medicine Mid →
Medicine High (medicine only shown while sick). Hold crafts.

| Dose | Tier 1 (Metal Shards) | Tier 2–3 (green / blue item) | Tier 4 (purple item) |
|---|---|---|---|
| Low | 50 shards → −20 % | 1 item → −20 % | 1 item → −30 % |
| Mid | 100 → −45 % | 2 → −45 % | 2 → −65 % |
| High | 200 → −100 % | 4 → −100 % | 3 → −100 % |

Tier 4 was 35 / 75 / 100 in the approved draft; changed to 30 / 65 / 100 so that a
bigger dose always removes more per item (75/2 = 37.5 beat 100/3 = 33.3).

## 4. Tier 1 — Metal Shards (most common)

| Disease | Cure |
|---|---|
| Rust Cough | Metal Shards |
| Spark Chills | Metal Shards |
| Shard Fever | Metal Shards |

## 5. Tier 2 — green (one per species: its Circulator)

| Disease | Cure | Hunt |
|---|---|---|
| Grazer Fever | Grazer Circulator | Grazer |
| Burrower Fever | Burrower Circulator | Burrower |
| Tracker Fever | Tracker Burrower Circulator | Tracker Burrower |
| Canister Fever | Canister Burrower Circulator | Canister Burrower |
| Scrounger Fever | Scrounger Circulator | Scrounger |
| Leaplasher Fever | Leaplasher Circulator | Leaplasher |
| Scrapper Fever | Scrapper Circulator | Scrapper |
| Spikesnout Fever | Spikesnout Circulator | Spikesnout |
| Skydrifter Fever | Skydrifter Circulator | Skydrifter |
| Plowhorn Fever | Plowhorn Circulator | Plowhorn (or Grimhorn, Arena) |
| Charger Fever | Charger Circulator | Charger |
| Lancehorn Fever | Lancehorn Circulator | Lancehorn |
| Longleg Fever | Longleg Circulator | Longleg |
| Bristleback Fever | Bristleback Circulator | Bristleback |
| Fanghorn Fever | Fanghorn Circulator | Fanghorn |
| Watcher Fever | Redeye Watcher Circulator | Redeye Watcher |
| Widemaw Fever | Widemaw Circulator | Widemaw |
| Clawstrider Fever | Clawstrider Circulator | Clawstrider |
| Elemental Fever | Elemental Clawstrider Circulator | Elemental Clawstrider |
| Corruptor Fever | Corruptor Circulator | Corruptor (Arena) |
| Bellowback Fever | Bellowback Circulator | Bellowback |
| Glinthawk Fever | Glinthawk Circulator | Glinthawk |
| Shell-Walker Fever | Shell-Walker Circulator | Shell-Walker |
| Stalker Fever | Stalker Circulator | Stalker |
| Ravager Fever | Ravager Circulator | Ravager |
| Snapmaw Fever | Snapmaw Circulator | Snapmaw |
| Sunwing Fever | Sunwing Circulator | Sunwing |
| Clamberjaw Fever | Clamberjaw Circulator | Clamberjaw |
| Rollerback Fever | Rollerback Circulator | Rollerback |
| Rockbreaker Fever | Rockbreaker Circulator | Rockbreaker |
| Behemoth Fever | Behemoth Circulator | Behemoth |
| Dreadwing Fever | Dreadwing Circulator | Dreadwing |
| Tideripper Fever | Tideripper Circulator | Tideripper |
| Shellsnapper Fever | Shellsnapper Circulator | Shellsnapper |
| Stormbird Fever | Stormbird Circulator | Stormbird |
| Thunderjaw Fever | Thunderjaw Circulator | Thunderjaw |
| Frostclaw Fever | Frostclaw Circulator | Frostclaw |
| Fireclaw Fever | Fireclaw Circulator | Fireclaw |
| Scorcher Fever | Scorcher Circulator | Scorcher |
| Slitherfang Fever | Slitherfang Circulator | Slitherfang |
| Tremortusk Fever | Tremortusk Circulator | Tremortusk |
| Slaughterspine Fever | Slaughterspine Circulator | Slaughterspine |
| Bilegut Fever | Bilegut Circulator | Bilegut (Burning Shores) |
| Waterwing Fever | Waterwing Circulator | Waterwing (Burning Shores) |
| Bandit's Grime | Bronze Ingot | human enemies (also supply caches) |
| Hunter's Mange | Pristine Tooth | any animal |

## 6. Tier 3 — blue (one per species: its only blue part)

| Disease | Cure | Hunt |
|---|---|---|
| Grazer Blight | Grazer Rotor Horn | Grazer |
| Burrower Blight | Apex Burrower Heart | Apex Burrower |
| Tracker Blight | Apex Tracker Burrower Heart | Apex Tracker Burrower |
| Canister Blight | Apex Canister Burrower Heart | Apex Canister Burrower |
| Scrounger Blight | Scrounger Spark Coil | Scrounger |
| Leaplasher Blight | Leaplasher Spark Coil | Leaplasher |
| Scrapper Blight | Scrapper Radar | Scrapper |
| Spikesnout Blight | Spikesnout Sac Webbing | Spikesnout |
| Skydrifter Blight | Apex Skydrifter Heart | Apex Skydrifter |
| Plowhorn Blight | Apex Plowhorn Heart | Apex Plowhorn (or Grimhorn, Arena) |
| Charger Blight | Charger Horn | Charger |
| Longleg Blight | Apex Longleg Heart | Apex Longleg |
| Bristleback Blight | Apex Bristleback Heart | Apex Bristleback |
| Watcher Blight | Apex Redeye Watcher Heart | Apex Redeye Watcher |
| Widemaw Blight | Apex Widemaw Heart | Apex Widemaw |
| Clawstrider Blight | Apex Clawstrider Heart | Apex Clawstrider |
| Elemental Blight | Elemental Clawstrider Sac Webbing | Elemental Clawstrider |
| Corruptor Blight | Corruptor Primary Nerve | Corruptor (Arena) |
| Bellowback Blight | Bellowback Sac Webbing | Bellowback |
| Glinthawk Blight | Apex Glinthawk Heart | Apex Glinthawk |
| Shell-Walker Blight | Apex Shell-Walker Heart | Apex Shell-Walker |
| Stalker Blight | Stalker Primary Nerve | Stalker |
| Ravager Blight | Ravager Primary Nerve | Ravager |
| Snapmaw Blight | Snapmaw Sac Webbing | Snapmaw |
| Sunwing Blight | Sunwing Shield Caster | Sunwing |
| Clamberjaw Blight | Clamberjaw Primary Nerve | Clamberjaw |
| Rollerback Blight | Rollerback Primary Nerve | Rollerback |
| Rockbreaker Blight | Rockbreaker Primary Nerve | Rockbreaker |
| Behemoth Blight | Behemoth Primary Nerve | Behemoth |
| Dreadwing Blight | Dreadwing Primary Nerve | Dreadwing |
| Tideripper Blight | Tideripper Primary Nerve | Tideripper |
| Stormbird Blight | Stormbird Primary Nerve | Stormbird |
| Thunderjaw Blight | Thunderjaw Primary Nerve | Thunderjaw |
| Frostclaw Blight | Frostclaw Sac Webbing | Frostclaw |
| Fireclaw Blight | Fireclaw Sac Webbing | Fireclaw |
| Scorcher Blight | Scorcher Primary Nerve | Scorcher |
| Slitherfang Blight | Slitherfang Primary Nerve | Slitherfang |
| Tremortusk Blight | Tremortusk Primary Nerve | Tremortusk |
| Bilegut Blight | Bilegut Sac Webbing | Bilegut (Burning Shores) |
| Waterwing Blight | Waterwing Primary Nerve | Waterwing (Burning Shores) |
| Outlaw's Rot | Silver Ingot | human enemies (also supply caches) |
| Boar Tick Fever | Boar Hide | boars |
| Squirrel Pox | Squirrel Hide | squirrels |
| Fox Mange | Fox Hide | foxes |
| Bone-Ache | Pristine Skull | any animal |

No blue tier for: Lancehorn, Fanghorn, Shellsnapper, Slaughterspine (they have no
blue part of their own that is confirmed; they get green and purple diseases).

## 7. Tier 4 — purple and orange (bosses, Apex, key parts)

| Disease | Cure | Hunt |
|---|---|---|
| Slaughterspine Plague | Apex Slaughterspine Heart | Apex Slaughterspine |
| Thunderjaw Plague | Apex Thunderjaw Heart | Apex Thunderjaw |
| Thunderjaw Tail-Rot | Thunderjaw Tail (orange) | Thunderjaw |
| Dreadwing Plague | Apex Dreadwing Heart | Apex Dreadwing |
| Dreadwing Fang-Rot | Dreadwing Metal Fang | Dreadwing |
| Stormbird Plague | Apex Stormbird Heart | Apex Stormbird |
| Storm Sickness | Stormbird Storm Cannon (orange) | Stormbird |
| Tremortusk Plague | Apex Tremortusk Heart | Apex Tremortusk |
| Tusk-Rot | Tremortusk Tusk (orange) | Tremortusk |
| Slitherfang Plague | Apex Slitherfang Heart | Apex Slitherfang |
| Earthgrinder Rot | Slitherfang Earthgrinder | Slitherfang |
| Fireclaw Plague | Apex Fireclaw Heart | Apex Fireclaw |
| Frostclaw Plague | Apex Frostclaw Heart | Apex Frostclaw |
| Scorcher Plague | Apex Scorcher Heart | Apex Scorcher |
| Scorcher Ear-Rot | Scorcher Scanning Ear (orange) | Scorcher |
| Behemoth Plague | Apex Behemoth Heart | Apex Behemoth |
| Behemoth Crush | Behemoth Force Loader | Behemoth |
| Rockbreaker Plague | Apex Rockbreaker Heart | Apex Rockbreaker |
| Rockbreaker Claw-Rot | Rockbreaker Mining Claw | Rockbreaker |
| Tideripper Plague | Apex Tideripper Heart | Apex Tideripper |
| Tideripper Fin-Rot | Tideripper Tail Fin | Tideripper |
| Ravager Plague | Apex Ravager Heart | Apex Ravager |
| Snapmaw Plague | Apex Snapmaw Heart | Apex Snapmaw |
| Clamberjaw Plague | Apex Clamberjaw Heart | Apex Clamberjaw |
| Clamberjaw Dust Lung | Clamberjaw Tail Duster | Clamberjaw |
| Stalker Plague | Apex Stalker Heart | Apex Stalker |
| Stalker Shadow-Rot | Stalker Stealth Generator (orange) | Stalker |
| Stalker Mine Fever | Stalker Mine Launcher | Stalker |
| Elemental Plague | Apex Elemental Clawstrider Heart | Apex Elemental Clawstrider |
| Clawstrider Tail-Rot | Clawstrider Razor Tail (orange) | Clawstrider |
| Shellsnapper Plague | Apex Shellsnapper Heart | Apex Shellsnapper |
| Shell Bolt Rot | Shellsnapper Shell Bolt | Shellsnapper |
| Rollerback Plague | Apex Rollerback Heart | Apex Rollerback |
| Hammer-Tail Rot | Rollerback Hammer Tail (orange) | Rollerback |
| Bilegut Plague | Apex Bilegut Heart | Apex Bilegut (Burning Shores) |
| Lancehorn Drill-Rot | Lancehorn Drill Horn | Lancehorn |
| Fanghorn Antler-Rot | Fanghorn Antler | Fanghorn |
| Burrower Echo-Rot | Burrower Soundshell | Burrower |
| Skydrifter Tail-Rot | Skydrifter Razor Tail | Skydrifter |
| Glinthawk Beak-Rot | Glinthawk Beak | Glinthawk |
| Widemaw Tusk-Rot | Widemaw Tusk | Widemaw |
| Shell-Walker Shock | Shell-Walker Lightning Gun | Shell-Walker |
| Longleg Burner-Rot | Longleg Wing Burner (orange) | Longleg |
| Bristleback Tusk-Rot | Bristleback Tusk (orange) | Bristleback |
| Plowhorn Horn-Rot | Plowhorn Horn (orange per game8, suspicious) | Plowhorn |
| Brainstem Fever | Luminous Brainstem | Apex Thunderjaw / Dreadwing / Slaughterspine |
| Crystal Lung | Crystal Braiding | large machines |
| Sludge Blood | Volatile Sludge | large / Apex machines |
| Gold Fever | Gold Ingot | human enemies (also valuables caches) |
| Raccoon Fever | Raccoon Bone | raccoons |
| Duck Plague | Duck Wishbone | ducks |
| Lizard Rot | Horned Lizard Bone | horned lizards |
| Pelican Fever | Pelican Wishbone | pelicans |
| Peccary Plague | Peccary Bone | peccaries |

## 8. Food rations by hunger level (S10)

Low / Mid / High stay as today (Low 1 portion +15, Mid 3 portions +55, High 5
portions +100: bigger is better value); the ingredients of each portion depend
on how full the bar is when you craft.

| Hunger blocks | Ingredients per portion |
|---|---|
| 1–3 (0–30 %) | Wild Meat (white) only |
| 4–6 (30–60 %) | Wild Meat + 1 green meat (any of: Bird Meat, Mountain Mutton, Eastern Beast Rib, Southern Beast Haunch, Desert Reptile Meat, Jungle/Desert/Eastern Bird Wing, Whole Snowbird, Freshwater/Coldwater/Saltwater Fish, Crunchy Scorpion) |
| 7–9 (60–90 %) | Wild Meat + 1 green meat + Rich Meat (blue) |
| 10 (90–100 %) | purple only — **there is no purple meat in the game**; proposal: Fiberzest (the only purple food) |

## Open points for you

1. Food block 10: Fiberzest is a plant, not meat. OK, or another purple item?
2. Humans: wikis do not confirm that human camps respawn after the story.
   Ingots also come from supply caches, so I kept Bronze / Silver / Gold Ingot.
3. game8 marks some key parts orange (Legendary). I put them in tier 4.
4. Disease names are placeholders; rename any you want.
