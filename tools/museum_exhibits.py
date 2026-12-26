"""Museum captions and the retail hand-model keys for Ash's inventory slots."""
from dataclasses import dataclass


@dataclass(frozen=True)
class Exhibit:
    title: str
    models: tuple
    caption: str
    description: str
    stats: str
    origin: str = ""
    wardrobe_piece: tuple = ()
    show_saw: bool = True
    recollection: int = 0


# The order follows the actual display aisles. Multiple editions use the same
# hand mesh where they do in the title. The Gatling barrel is a separate prop.
WEAPONS = [
    Exhibit("Boomstick", ("sgun",), "Ash's double-barreled shotgun.", "Ash's trademark double-barrel follows him through Dearborn's past and present. His standard shells give way to shrapnel or explosive rounds as the fight gets worse.", "Firearm  |  Long range  |  Slow  |  Standard damage: moderate"),
    Exhibit("Upgraded Shotgun", ("sgrd",), "The shotgun with a drum fitted.", "The drum below the receiver marks the upgraded shotgun. It keeps the boomstick's three shell types and fires again sooner between shots.", "Firearm  |  Long range  |  Medium rate  |  Shotgun shells"),
    Exhibit("Sawn-off Shotgun", ("sgun",), "An alternate shotgun entry.", "Dearborn's arsenal lists a sawn-off alongside the standard shotgun. Both appear in Ash's hand with the same worn stock and twin barrels.", "Firearm  |  Shotgun variant  |  Shotgun shells"),
    Exhibit("Pistol", ("pstl",), "Ash's quick-firing sidearm.", "The pistol gives Ash a quick follow-up shot when a Deadite is still on its feet. It takes standard, armor-piercing and incendiary rounds.", "Firearm  |  Medium range  |  Fast  |  Standard damage: low"),
    Exhibit("Long-barrel Pistol", ("areb",), "An extended muzzle on Ash's sidearm.", "The long-barrel variant keeps the standard sidearm's grip and frame. Seen in profile, its muzzle reaches well past the end of the slide.", "Firearm  |  Pistol variant  |  Pistol rounds"),
    Exhibit("Hand Cannon", ("achc",), "A heavy sidearm from Dearborn's past.", "Dearborn's historic hand cannon carries a broad muzzle on a compact frame. Ash can find solid rounds and grape-shot for this slow-firing sidearm.", "Firearm  |  Long range  |  Slow  |  Grape-shot damage: high"),
    Exhibit("Chainsaw", ("chsw",), "Ash's signature right-hand attachment.", "A red motor housing and a long cutting bar take the place of Ash's right hand. It is the starting point for the saw upgrades shown beside it.", "Melee  |  Hand-to-hand  |  Slow  |  Damage: low"),
    Exhibit("Sharpened Chainsaw", ("chsw",), "The sharpened version of the hand saw.", "A sharpened chain is the first variation on Ash's familiar hand saw. The upgrade sits inside the same battered housing.", "Melee  |  Hand-to-hand  |  Slow  |  Damage: low"),
    Exhibit("Power Chainsaw", ("chsw",), "The new-motor chainsaw variant.", "The change on this saw is under the cover. A replacement motor sits inside the familiar casing, leaving the outline of the original attachment intact.", "Melee  |  Chainsaw variant  |  No ammunition"),
    Exhibit("Diamond Chainsaw", ("csdd",), "Ash's diamond-bladed upgrade.", "The diamond-bladed saw is the upgrade you can pick out by sight. Its cutting bar and housing change, and it hits harder than the original.", "Melee  |  Hand-to-hand  |  Slow  |  Damage: moderate"),
    Exhibit("Shovel", ("shvl",), "An ordinary tool pressed into service.", "The worn spade is one of the simplest shapes in Ash's arsenal. The game gives it a quick swing within hand-to-hand range.", "Melee  |  Hand-to-hand  |  Fast  |  Damage: low"),
    Exhibit("Sharpened Shovel", ("shvl",), "The shovel's sharpened variant.", "Ash gets more mileage out of a familiar tool. Its sharpened edge is a separate upgrade, carried on the same long handle and spade as the original.", "Melee  |  Shovel variant  |  No ammunition"),
    Exhibit("Sickle", ("askl",), "A curved blade from historic Dearborn.", "The hooked blade makes a distinct silhouette among the period weapons. Ash's version has its own hand model.", "Melee  |  Hand-to-hand  |  Fast  |  Damage: low to moderate"),
    Exhibit("Sword", ("swrd",), "Steel from Dearborn's earlier days.", "A long straight blade and a short guard distinguish the sword from the sickle. Both are quick melee weapons in the inventory.", "Melee  |  Hand-to-hand  |  Fast  |  Damage: low to moderate"),
    Exhibit("Electric Sword", ("swrd",), "An alternate form of the sword.", "At rest, the electric sword looks like the ordinary blade beside it. Ash carries both versions by the same short guard and hilt.", "Melee  |  Sword variant  |  No ammunition"),
    Exhibit("Leecher", ("bdlr",), "A blood-drawing melee attachment.", "The Leecher introduces the equipment built around Deadite blood. Compare its narrow front end with the Exsanguinator on the next stand.", "Melee  |  Hand-to-hand  |  Fast  |  Damage: moderate"),
    Exhibit("Exsanguinator", ("exsa",), "A Deadite-blood collection and spray unit.", "The Exsanguinator combines a melee attachment and a blood sprayer. Its reservoir gives the device a heavier profile than the Leecher.", "Melee / spray  |  Short range  |  Deadite blood  |  Damage: moderate"),
    Exhibit("Gatling Gun", ("ggbs","ggbl"), "The rotary gun, with its full barrel cluster.", "A belt of brass cartridges feeds the heavy receiver behind a cluster of rotating barrels. The Gatling gun has the fastest listed firing rate in this collection.", "Firearm  |  Long range  |  Very fast  |  Gatling rounds"),
    Exhibit("Spray Pump", ("spry",), "Ash's short-range gasoline sprayer.", "A reservoir and a short nozzle give the spray pump its compact shape. Its gasoline stream reaches a shorter distance than Ash's firearms.", "Spray  |  Short range  |  Continuous  |  Damage: low to moderate"),
    Exhibit("Flamethrower", ("flam",), "A flame projector fed by gasoline.", "The longer nozzle distinguishes the flamethrower from the spray pump. The inventory gives its continuous flame a high damage rating.", "Spray  |  Short range  |  Continuous  |  Damage: high"),
    Exhibit("Launcher", ("lchr",), "One launcher, three ammunition types.", "The launcher has separate inventory cards for dynamite, flares and Molotov rounds. Each changes the effect of the same weapon.", "Firearm  |  Long range  |  Slow  |  Three ammunition types"),
    Exhibit("Molotov Cocktail", ("mltv",), "A throwable from Ash's inventory.", "A glass bottle and a rag distinguish the Molotov from the rest of Ash's inventory. He carries it as a throwable, and the launcher has its own Molotov round.", "Projectile  |  Short to medium range  |  Medium rate  |  Damage: high"),
    Exhibit("Dynamite", ("dyna",), "Dearborn's throwable explosive.", "Ash can carry dynamite as a throwable. It also appears as a launcher round, with a separate long-range inventory card.", "Projectile  |  Short to medium range  |  Slow  |  Damage: very high"),
    Exhibit("Flare", (), "A signal round for the launcher.", "A flare is one of three rounds Ash can use in the launcher. This unlit example is a museum reconstruction of the ammunition.", "Launcher ammunition  |  Long range  |  Slow  |  Damage: moderate to high"),
    Exhibit("Silver Chainsaw", (), "Polished steel from Crystal Lake.", "The clerk from Housewares brought a little something for overtime. A polished silver housing catches the light above the same familiar cutting bar. Ash wears this saw with both of his crossover outfits.", "Melee  |  Wrist attachment  |  Chainsaw variant", "Freddy vs. Jason vs. Ash", (18,19)),
    Exhibit("Medieval Ash's Sword", (), "The steel blade from Ash's armored wrist.", "The locals gave the man from the sky a suit of armor. Ash supplied his own idea of a right hand. The long blade and fitted cuff are the very pieces he wears with his medieval outfit.", "Melee  |  Wrist attachment  |  Medieval outfit", "Medieval Ash's wardrobe equipment", (7,5)),
]

# Each pair selects the actual wardrobe preview mesh and texture indices.
COSTUMES = [
    Exhibit("Original Ash", ((0,0),(1,1),(2,2),(3,3)), "Blue shirt, leather harness, bad weekend.", "A night at the Knowby cabin cost Ash his right hand and most of a good shirt. The leather harness puts his boomstick right where he can reach it with the hand he's got left.", "Starting outfit in Dearborn", "Chainsaw and harness first seen in Evil Dead II (1987)"),
    Exhibit("Medieval Ash", ((2,2),(4,4),(5,0),(6,1),(7,5)), "A little insurance against the Army of Darkness.", "Ash fell through time at the end of Evil Dead II. By the siege of Arthur's castle, the guy from Housewares had traded up to armor. He kept the shotgun.", "Unlock by defeating Nathaniel Payne", "Armored Ash first seen in Army of Darkness (1992)"),
    Exhibit("Deadite Ash", ((0,6),(1,7),(2,8),(3,9)), "The cabin got its hands on him.", "Same torn shirt. Same saw. Then Ash smiles, and every tooth in his head looks like it belongs to somebody else. That's what the woods sent back.", "Unlock by clearing all five Arcade challenges in one area", "Possessed Ash first seen in Evil Dead II (1987)"),
    Exhibit("Ashley K. Williams", ((6,1),(8,10),(9,11),(10,12)), "Another world's answer to the Deadites.", "Another world got its own Williams. Ashley K. comes to Dearborn with a saw on her wrist, a shotgun in her good hand, and a white shirt that'll never wash clean.", "Unlock by completing Story Mode", "Character debut in Army of Darkness vol. 3 #1 (2012)"),
    Exhibit("Crystal Lake Ash", ((2,2),(15,16),(11,13),(18,19)), "Jason's mask, broken beneath the nose.", "Two eyeholes, one red chevron and a ragged break under the nose. Ash's boomstick did that. He wears what is left of Jason's mask over one temple, leaving his good side free for pictures.", "Unlock by defeating Jason in Crystal Lake Arcade", "Outfit inspired by Freddy vs. Jason vs. Ash"),
    Exhibit("Elm Street Ash", ((2,2),(15,16),(12,14),(18,19)), "Krueger's hat, Housewares attitude.", "Freddy wants his fedora back. Ash hung the glove on his belt and told him he'd sleep on it.", "Defeat all three bosses in one Boss Rush", "Outfit inspired by Freddy vs. Jason vs. Ash"),
    Exhibit("S-Mart Ash", ((19,20),(14,15)), "S-Mart's man in Housewares.", "Housewares finally got its clerk back. Ash even put on the tie. Then something came down the aisle that the employee handbook didn't cover.", "Max out Ash's health capacity in Story Mode", "First seen in Army of Darkness, the S-Mart ending"),
    Exhibit("The King", ((2,2),(16,17)), "Two gold guitars and a red sash.", "Check the back of the cape. Two gold guitars spell out exactly who Ash thinks is headlining tonight. The rhinestones on that ivory jumpsuit can probably be seen from the parking lot.", "Earn an A on Stunning Performance in Colonial Dearborn", "Cover of Army of Darkness: Shop Till You Drop Dead #4"),
    Exhibit("Presidential Ash", ((2,2),(17,18)), "One man. One vote. One chainsaw.", "A red tie, a flag down one side of his suit, and black shoes polished for the cameras. Somebody finally gave Ash a podium. His campaign promises to cut through red tape.", "Clear one Arcade challenge in each of the six areas", "Army of Darkness: Election Special"),
    Exhibit("Latverian Ash", ((2,2),(20,21),(21,21)), "Latveria's new head of Housewares.", "Scarlet Witch drops a Doombot with one punch. Ash borrows its armor to sneak into Doom's library. The guard buys it. The Necronomicon doesn't.", "Unlock by defeating Eldridge in the Civil War Showdown", "Marvel Zombies vs. The Army of Darkness #4", show_saw=False),
    Exhibit("Hail to the King Ash", ((0,0),(1,1),(2,2),(3,3),(22,22),(23,22),(24,23),(25,24)), "Awarded for completing New Game+", "The crown sits crooked. The cape already has a tear in it. His Majesty kept the blue shirt and spent the royal treasury on gold plating for the chainsaw and boomstick.", "Complete New Game+ to claim the crown", "New Game+  |  Hail to the King", show_saw=False),
]
