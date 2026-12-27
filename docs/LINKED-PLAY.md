# Linked play: racing against other PCs

Up to four players race each other, each on an own PC, as cabinets linked in the arcade. One PC is the host, the others
join it. It works in the home network and over the internet. (Open for testing: tried with up to four games on one PC,
also with delay and lost packets; not yet between PCs over the internet.)

**Before you start, on every PC**

- the same version of the package, set up and started once alone (so that the first start is done);
- Windows asks once whether the game and the launcher may use the network: allow it.

## The easiest way: a public room (internet, no code, no router setup)

1. **Host:** start the launcher, open **Network / Link**, enter your name and click **Open a public room**.
2. **The others:** the room appears in the list on the same page at once - click **Join**. A game that is played alone
   also says for a few seconds when a room opens.
3. **Host:** when all are listed, click **Start the game for everyone**. Then as below from step 5.

The launchers of a public room stay open, unseen, while the game runs: the connection goes through them. They end with the game.

How it works: the list is a public notice board on the internet (ntfy.sh, free, no account). It says the host's name and how
many are in - never an address. Who joins exchanges addresses with the host in a sealed message only the two can read, and both
PCs then connect directly through their routers; nothing of the game passes a server. No port has to be opened. Two players
whose routers both give every connection a new port ("strict" or "symmetric" NAT) cannot meet this way: use a private room.
**Show public rooms** off: the launcher and the game make no connection to the notice board at all.

## A private room (home network or internet, with an invite code)

1. **All:** start `Thrill Drive 3 Launcher.exe` and open **Network / Link**.
2. **Host (one of you):** enter your name and click **Open a private room**. The launcher shows an invite code
   (like `K7QF-2M9A-XP3D`). Send it to the others, by chat for example (**Copy** puts it into the clipboard).
3. **The others:** enter your name, type or paste the code under **Join the room** and click **Join**.
   In the same home network no code is needed: click **Rooms in the local network** and pick the room.
4. **Host:** wait until all are listed in the room (with their ping), then click **Start the game for everyone**.
   The game now starts on all PCs at once. The guests do nothing: their game starts by itself.
5. **In the game:** one player presses START and picks course and car. On the other PCs the game shows the
   GAME JOINING PERIOD: press START there within that time to join the race. Whoever does not, drives alone.
6. After the race everyone is back at the title, and the next race starts the same way (step 5).

The launcher gives every PC its own cabinet number and sets the rest: nothing has to be entered by hand.

If **Open a private room** cannot open the room for the internet: the launcher asks your router to let the others in, and some
routers refuse. Then pass the port on by hand in the router (UDP 5790 and TCP 5790 to the host PC), or let another
player be the host. In the home network this does not matter.

## By hand, without a room (for fixed cabinets that are always linked)

1. **Host PC:** launcher > **Network / Link**, "This cabinet": **Host: the others join this PC**. NETWORK ID: 1.
2. **Every other PC:** "This cabinet": **Join a host**. Host address: `auto` in the same home network (the game finds
   the host itself), otherwise the host PC's name or IP address. NETWORK ID: 2, 3, 4 - each PC a different one.
3. Start the game on all PCs with PLAY, the host first; the order of the others does not matter.
4. Race as above (step 5). These settings stay: from now on just start the games.

Over the internet this way the host's router must pass UDP port 5790 on to the host PC.

## Starting all PCs at once

That is **Start the game for everyone** in the room. With the settings made by hand each PC is started on its own; a
guest that starts later finds the host by itself.

## In the game

The game says over the picture what the connection does: who joined or left, who is choosing or loading, that the host
is not reached, that the line is weak, that two PCs use the same NETWORK ID. Launcher > Network / Link > "In the game"
turns these notices on and off (online and local network apart), shows the ping all the time, and evens out a weak
connection. The waiting room shows each player's ping to the host.
