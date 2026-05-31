# TP Vétronique — Analyse et injection sur bus CAN automobile

> Reverse engineering du réseau interne d'un véhicule sur maquette pédagogique :
> écoute des trames CAN, décodage des commandes, modélisation en base de données
> DBC, puis développement d'une extension en C qui injecte ses propres trames
> pour automatiser une fonction (système type ADAS).

Projet réalisé en binôme dans le cadre du **Master Cybersécurité des Systèmes
Embarqués** (UBS Lorient), sur 3 séances de travaux pratiques.
Banc utilisé : maquette **MT-CAN-LIN-BSI**. Outils : **MuxTrace**, **DBEdit**,
**Code::Blocks** (langage C).

---

## Sommaire

1. [Contexte](#contexte)
2. [Architecture réseau de la maquette](#architecture-réseau-de-la-maquette)
3. [Trames décodées](#trames-décodées)
4. [Bases de données DBC](#bases-de-données-dbc)
5. [Extension MuxTrace : scénario « Sécurité Active »](#extension-muxtrace--scénario--sécurité-active-)
6. [Structure du dépôt](#structure-du-dépôt)
7. [Compilation](#compilation)

---

## Contexte

Sur une voiture moderne, les organes ne sont pas câblés directement entre eux :
ils communiquent via un **bus CAN** (Controller Area Network), un réseau où une
trentaine de calculateurs échangent des messages courts. Ce protocole, conçu
pour la fiabilité, n'embarque **ni authentification ni chiffrement** : tout nœud
raccordé peut lire l'intégralité du trafic et émettre des trames que les
calculateurs accepteront sans vérification. C'est précisément cette propriété
qui en fait un sujet de cybersécurité.

L'objectif du TP : se brancher en écoute (prise OBDII), décoder par observation
le rôle des trames, modéliser le tout dans une base de données, puis démontrer
qu'un programme tiers peut **commander la maquette** en forgeant ses propres
messages.

---

## Architecture réseau de la maquette

La maquette s'organise autour du **BSI** (Boîtier de Servitude Intelligent),
passerelle centrale qui relaie les messages entre trois bus CAN :

| Bus            | Débit       | Domaine          | Calculateurs principaux              |
| -------------- | ----------- | ---------------- | ------------------------------------ |
| **CAN HS I/S** | 500 kbit/s  | Inter-systèmes   | Moteur (1320), ESP (7800), Airbag    |
| **CAN LS CAR** | 125 kbit/s  | Carrosserie      | Volant (CV00), Airbag (6570)         |
| **CAN LS CONF**| 125 kbit/s  | Confort          | Porte conducteur (6032), Clim (8080) |

Structure d'une trame CAN observée :

```
SOF | ID (11 bits) | RTR | DLC | DATA (0 à 8 octets) | CRC | ACK | EOF
```

Le **port OBDII** (connecteur 16 voies, ISO 15765-4) expose le bus haute vitesse
sur les broches 6 (CAN High) et 14 (CAN Low) — c'est le point d'entrée standard,
et la principale surface d'attaque physique d'un véhicule.

---

## Trames décodées

Méthode appliquée pour chaque fonction : **stimuler** physiquement la maquette,
**repérer** la trame qui change au même instant, **isoler** l'octet porteur,
puis **calculer** la loi de conversion `physique = a · octet + b`.

| Fonction          | ID (hex) | Bus    | Octet | Décodage / formule                          |
| ----------------- | -------- | ------ | ----- | ------------------------------------------- |
| Régime moteur     | `0x208`  | I/S    | 0     | `tr/min = octet × 33,33`                    |
| Vitesse véhicule  | `0x44D`  | I/S    | 0     | `km/h = octet × 2,5`                         |
| Comodo éclairage  | `0x612`  | I/S    | 1     | quartet bas = phares, quartet haut = clignotants |
| Rétroviseurs      | `0x115`  | CONF   | 1     | quartet haut = mouvement, quartet bas = sélection |
| Lève-vitre        | `0x14C`  | CONF   | 1     | `1` = bas, `8` = haut                        |
| Essuie-glace      | `0x592`  | CONF   | 2     | quartet haut : `1` inter, `2` lent, `4` rapide |
| Dégivrage         | `0x12D`  | CONF   | 6     | `9` = off, `13` = on                          |

Détail des états du comodo (`0x612`, octet 1) :

| État                | Valeur octet 1 | Champ concerné |
| ------------------- | -------------- | -------------- |
| Tout éteint         | `0x01`         | quartet bas    |
| Feux de croisement  | `0x03`         | quartet bas    |
| Feux de route       | `0x07`         | quartet bas    |
| Clignotant droit    | `0x06`         | quartet haut   |
| Clignotant gauche   | `0x0A`         | quartet haut   |

---

## Bases de données DBC

Les octets bruts sont illisibles à l'échelle d'un véhicule. Chaque signal décodé
a donc été formalisé dans une base **DBC** (une par bus), créée avec DBEdit :

- [`base de donees/base_donne_CAN_IS.DBC`](base%20de%20donees/base_donne_CAN_IS.DBC)
  — régime moteur, vitesse, comodo.
- [`base de donees/base_donne_CAN_CONF.DBC`](base%20de%20donees/base_donne_CAN_CONF.DBC)
  — rétroviseurs, essuie-glace, lève-vitre, dégivrage.

Chargée dans MuxTrace, la base traduit automatiquement les codes bruts en
grandeurs physiques (`0x5A` → « 3000 tr/min ») et permet, via le générateur de
trames, de piloter la maquette en valeurs lisibles plutôt qu'en hexadécimal.

> ℹ️ Dans le format DBC, l'identifiant CAN est stocké en **décimal**
> (`BO_ 1554` = `0x612`, `BO_ 1101` = `0x44D`, `BO_ 1426` = `0x592`).

---

## Extension MuxTrace : scénario « Sécurité Active »

MuxTrace permet de charger une **DLL** (écrite en C) qui reçoit le trafic en
temps réel via des fonctions de rappel et peut émettre ses propres trames.

Scénario implémenté — automatisation des feux en condition de danger :

> **Si** la vitesse dépasse 110 km/h (`0x44D`) **et** que les essuie-glaces sont
> en mode rapide (`0x592`, quartet haut de l'octet 2 = `4`), **alors** la DLL
> envoie la commande d'allumage des feux de croisement (`0x612`, octet 1 ← `0x03`)
> sur le bus I/S.

```c
// Cœur de la logique (voir PrgMux_Skeleton.cpp : OnCanEvent)
if (vitesseElevee && modePluieIntense) {
    CanCmd_Msg_Tx.bData[1] = (CanCmd_Msg_Tx.bData[1] & 0xF0) | 0x03; // croisement
    CanSendMsg(0, BUS_IS, &CanCmd_Msg_Tx);                           // injection
}
```

La commande forgée a bien été acceptée et exécutée par la maquette, démontrant
qu'un nœud logiciel tiers peut agir sur des actionneurs réels dès lors qu'il
connaît le langage du véhicule.

---

## Structure du dépôt

```
.
├── README.md                       # ce fichier
├── base de donees/                 # bases de données DBC
│   ├── base_donne_CAN_IS.DBC
│   └── base_donne_CAN_CONF.DBC
├── codesourceETfichierDLL/2026/     # extension MuxTrace (projet Code::Blocks)
│   ├── PrgMux_Skeleton.cpp         # ← scénario (fonctions de rappel)
│   ├── main.cpp / main.h           # point d'entrée DLL (DllMain)
│   ├── prgmux.c / prgmux.h         # SDK MuxTrace (NE PAS MODIFIER)
│   ├── refmux.h                    # définitions des structures CAN/LIN/ISO
│   ├── ModuleTP3_2026.cbp          # projet Code::Blocks
│   └── ExampleTP2026.dll           # DLL compilée
```

> Les fichiers `prgmux.c/.h` et `refmux.h` proviennent du SDK MuxTrace
> (© Annecy Electronique) et **ne doivent pas être modifiés** : ils définissent
> l'interface entre l'extension et le logiciel.

---

## Compilation

Le projet cible Windows (la DLL utilise `windows.h` et l'API MuxTrace).

- Ouvrir `codesourceETfichierDLL/2026/ModuleTP3_2026.cbp` dans **Code::Blocks**.
- Compiler en configuration *Release* → produit `bin/Release/ExampleTP2026.dll`.
- Charger cette DLL depuis MuxTrace (mode programmation), maquette branchée.

Les répertoires `obj/` et `bin/` sont des artefacts de build (ignorés par git).
