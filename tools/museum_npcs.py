"""NPC Displays. Use living crowd outfits and poses without starting any AI scripts."""
from museum_exhibits import Exhibit

# Each section follows its wall or island in visitor order. The two dog entries
# Dog1 and FriendlyDog use identical geometry, skin keys and animations.
NPCS = []


def section(label, figures):
    for title, outfit, clip, key, caption, description in figures:
        NPCS.append(Exhibit(title, (outfit, clip, key), caption, description, label))


section("Dearborn  |  The outbreak", [
    ("Trisha", "Trisha", 285, 38, "Live from Dearborn.",
     "A microphone, a tape and a few words of ancient Sumerian. Trisha's broadcast gave everyone in Dearborn a front row seat to the end of the world."),
    ("Professor Eldridge", "Eldridge", 308, 16, "An expert on the Book.",
     "Eldridge brought his scholarship to a television studio. Ash spent the next few centuries chasing him through the holes he left in time."),
    ("Police Sergeant", "CopSgt", 305, 21, "Holding the line.",
     "A badge carries some weight at a barricade. Ash has a harder time explaining why the man coming to help has a chainsaw for a hand."),
    ("Patrol Officer", "Cop", 305, 7, "On the night shift.",
     "The patrol officers were among the first to answer the call. Across the balcony, the Bestiary shows what became of some of them."),
    ("Priest", "Priest", 308, 29, "Sanctuary at the church.",
     "When the streets fill with Deadites, the church offers a moment of quiet. Trisha and Eldridge both make their way there."),
    ("Friendly Dog", "FriendlyDog", 0, 0, "A good dog in a bad town.",
     "Four paws, two sharp ears and a much better judge of character than most people Ash meets. Look for this dog's counterpart across the balcony."),
])

section("Dearborn  |  Campus", [
    ("Cheerleader", "Cheerleader", 310, 27, "In the school colours.",
     "The green and gold uniform makes her easy to spot. In the Bestiary, the same colours turn up on a very different member of the squad."),
    ("Student", "ThinStudent", 1000, 10, "Cap and campus colours.",
     "Students are scattered through Dearborn when the broadcast hits. A cap and a red shirt make this one easy to pick out in a crowd."),
    ("Undergraduate", "FatStudent", 285, 40, "Caught between classes.",
     "The students have a more immediate problem than exams. Ash has come to campus looking for a dead professor's notes."),
    ("Professor", "Professor", 307, 24, "A member of the faculty.",
     "Professor Knowby's research is one of Ash's few leads. Finding someone who can point him in the right direction is another matter."),
    ("Teacher", "Teacher", 306, 0, "School's out.",
     "A yellow suit and a neat blouse survive the first wave of chaos. The local faculty have had better days at work."),
])

section("Dearborn  |  Around town", [
    ("Businesswoman", "Businesswoman", 284, 11, "After office hours.",
     "Her pale suit catches the light under the streetlamps. The city's office workers had little warning before the dead took to the streets."),
    ("Jogger", "Jogger", 310, 3, "An evening run.",
     "Pink running gear was a sensible choice for a jog after dark. Tonight, having a head start counts for a lot more."),
    ("Local Woman", "Babe", 1000, 19, "A night downtown.",
     "A striped top and jeans make up one of the casual outfits worn around town. Even the quiet side streets have become dangerous."),
    ("Streetwalker", "Hooker", 310, 40, "Working the late shift.",
     "She knows these streets after dark. The trouble Ash brought back from the woods is new even to the regulars."),
    ("Resident", "FatLady", 282, 52, "Out on the town.",
     "Every block in Dearborn has its regular faces. A familiar yellow blouse might be the first thing a neighbour recognises in the dark."),
    ("Mechanic", "Mechanic", 1001, 16, "Grease and overalls.",
     "The cap and work overalls belong to a local mechanic. Ash could use a pair of skilled hands, especially with the way he treats a chainsaw."),
    ("Man in Leather", "LeatherJacket", 1001, 7, "Blue cap, black jacket.",
     "The shine of a leather jacket stands out in the bar crowd. Take a closer look at the seams and the cap under the gallery lights."),
    ("Biker", "Biker", 305, 3, "One of the regulars.",
     "Ash wanted a quiet drink at the bar. This is the kind of company he had before the television brought the whole evening to a halt."),
    ("Bar Patron", "Slob", 285, 21, "Last orders.",
     "This local came as he was, in a vest and jeans. For once, the biggest danger at the bar came from the television."),
    ("Banker", "Banker", 306, 8, "Still in his suit.",
     "Even in the middle of an outbreak, some people keep their ties on. The banker's dark suit marks him out among the downtown crowd."),
])

section("Early Dearborn  |  The settlement", [
    ("Mayor", "Mayor", 307, 14, "The face of the settlement.",
     "A scarlet coat and formal breeches announce the mayor well before he speaks. These streets are still a long way from the Dearborn Ash knows."),
    ("Gentleman", "RichBlackMan", 308, 18, "Dressed for a visit.",
     "The cut of his blue coat echoes the mayor's. Fine clothes are one way the residents of early Dearborn show their standing in town."),
    ("Williams", "Blacksmith", 285, 54, "The family blacksmith.",
     "Ash finds a familiar chin in the past. His ancestor Williams works a forge and knows a thing or two about putting silver to good use."),
    ("Villager", "BlackVillager2", 305, 12, "A neighbour of the smith.",
     "A work shirt and tall boots suit the muddy lanes of the settlement. The villagers know the Williams family long before Ash arrives."),
    ("Townsman", "BlackVillager", 284, 4, "Along the village road.",
     "Simple clothes in green and brown distinguish this villager from his neighbours. Ash needs local help to find his way around the settlement."),
    ("Cobbler", "Cobbler", 283, 12, "Shoes for the settlement.",
     "Long before the paved roads, a good pair of boots could last a traveller years. The cobbler kept the people of Dearborn on their feet."),
    ("Merchant", "Merchant", 310, 31, "Trade on the frontier.",
     "The merchant's waistcoat and stockings are a change from the work shirts around the forge. Travellers brought both goods and news to town."),
    ("Publican", "Publican", 1000, 5, "Behind the bar.",
     "Every era seems to have a place for Ash to get a drink. In the settlement, the publican keeps an ear open for news from the road."),
    ("Farmer", "Farmer", 282, 28, "From the outlying farms.",
     "For the families who work the fields, the woods are close to home. The Bestiary holds a grim reminder of what comes out of them."),
    ("Preacher", "Preacher", 307, 11, "A voice in the wilderness.",
     "The preacher's dark coat belongs to a much earlier Dearborn. Centuries later, people will still be looking to the church for shelter."),
])

section("Civil War  |  The two camps", [
    ("Union Soldier", "UnionSoldier", 306, 7, "In Union blue.",
     "The soldiers at the fort are trained to watch for an enemy in grey. Nothing in their orders covers a man arriving through a vortex."),
    ("Union Commander", "UnionCommander", 308, 12, "Command of the fort.",
     "Gold trim sets the officer apart from his men. Eldridge's arrival has given the garrison an entirely new front to defend."),
    ("Confederate Officer", "ConfedCommander", 307, 19, "Across the lines.",
     "The broad hat and red sash mark the officer in grey. Ash has to make his way between two camps to follow Eldridge through this war."),
    ("Confederate Soldier", "ConfederateSoldier", 305, 16, "On the other side.",
     "Both armies face a threat that can put fallen soldiers back on their feet. Their possessed counterparts stand together in the Bestiary."),
])


def display_positions():
    # The broadcast and town exhibits line the outer promenade. The two
    # central islands have a cross aisle between the village and both camps.
    return ([(x,1248,0,1) for x in (930,898,866,834,802,770)] +
            [(744,z,1,0) for z in (1286,1316,1346,1376,1406)] +
            [(x,1438,0,-1) for x in (770,802,834,866,898,930)] +
            [(958,z,-1,0) for z in (1406,1376,1346,1316)] +
            [(x,1320,0,-1) for x in (864,843,822,801,780)] +
            [(x,1364,0,1) for x in (780,801,822,843,864)] +
            [(x,1320,0,-1) for x in (899,921)] +
            [(x,1364,0,1) for x in (921,899)])
