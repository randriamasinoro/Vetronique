//   Extension MuxTrace — Scenario ADAS "Securite Active : Pluie & Vitesse"
//
//   Allume automatiquement les feux de croisement lorsque la vitesse depasse
//   110 km/h ET que les essuie-glaces sont en mode rapide (pluie intense).
//
//   Identifiants CAN issus de l'analyse du TP2 (reverse engineering).
//   Voir NOUVEAU_PROGRAMME.md pour la documentation detaillee.

#include <windows.h>
#include <stdio.h>
#include "prgmux.h"

// --- Identifiants CAN (analyse TP2) ---
#define ID_VITESSE      0x44D   // Vitesse vehicule (Bus I/S),  octet 0
#define ID_ESSUIE_GLACE 0x592   // Mode essuie-glace (Bus CONF), octet 2 (quartet haut)
#define ID_COMODO       0x612   // Commande phares (Bus I/S),    octet 1 (quartet bas)

// --- Numeros de bus sur la maquette ---
#define BUS_CONF        1       // CAN LS Confort
#define BUS_IS          3       // CAN HS Inter-systemes

// --- Parametres du scenario ---
#define FACTEUR_VITESSE 2.5f    // Conversion octet -> km/h (mesure TP2)
#define SEUIL_VITESSE   110.0f  // Seuil de declenchement (km/h)
#define MODE_RAPIDE     4       // Valeur "essuie-glace rapide"
#define PHARE_CROISEMENT 0x03   // Quartet bas octet 1 de 0x612

// Passer a 1 pour tracer chaque trame CAN recue (verbeux)
#define DEBUG_VERBOSE   0

// --- Etat du systeme ---
static int ModePluieIntense = 0; // 1 = essuie-glaces rapides
static int VitesseElevee    = 0; // 1 = vitesse > seuil

// Trame de commande forgee (phares)
tCanMsg CanCmd_Msg_Tx;

// Trames de simulation de capteurs (utilisees par OnTimer pour les tests)
static tCanMsg TestVitesse_Msg;
static tCanMsg TestEssuieGlace_Msg;

/* GetInfos - Informations sur le plugin */
_EXTERNC int _MUXPRG GetInfos(char *szInfos, int *iVersion)
{
    strcpy(szInfos, "TP MuxTrace : Automatisation Feux (Vitesse + Pluie)");
    (*iVersion) = 0x100;
    return (1);
}

/*  OnStart - appelee au demarrage d'une session de communication.
    Retourne 0 en cas d'erreur. */
_EXTERNC int _MUXPRG OnStart(void)
{
    DisplayMsg("--- DEMARRAGE SCENARIO ADAS ---");
    DisplayMsg("Conditions : Vitesse > 110 km/h ET Essuie-Glace Rapide");

    // Trame de commande des phares (0x612) : phares OFF par defaut
    ZeroMemory(&CanCmd_Msg_Tx, sizeof(CanCmd_Msg_Tx));
    CanCmd_Msg_Tx.dwIdent  = ID_COMODO;
    CanCmd_Msg_Tx.eTypeId  = CAN_ID_STD;
    CanCmd_Msg_Tx.wDataLen = 5;
    CanCmd_Msg_Tx.bData[1] = 0x01; // quartet bas = 1 -> phares OFF

    // Trame de simulation : vitesse (0x44D), octet 0
    ZeroMemory(&TestVitesse_Msg, sizeof(TestVitesse_Msg));
    TestVitesse_Msg.dwIdent  = ID_VITESSE;
    TestVitesse_Msg.eTypeId  = CAN_ID_STD;
    TestVitesse_Msg.wDataLen = 8;
    TestVitesse_Msg.bData[0] = 0x00;

    // Trame de simulation : essuie-glace (0x592), octet 2 (quartet haut)
    ZeroMemory(&TestEssuieGlace_Msg, sizeof(TestEssuieGlace_Msg));
    TestEssuieGlace_Msg.dwIdent  = ID_ESSUIE_GLACE;
    TestEssuieGlace_Msg.eTypeId  = CAN_ID_STD;
    TestEssuieGlace_Msg.wDataLen = 3;
    TestEssuieGlace_Msg.bData[2] = 0x00; // mode normal

    DisplayMsg("Simulation de capteurs activee");
    return (1);
}

/* OnStop - appelee a l'arret de la session. */
_EXTERNC int _MUXPRG OnStop(void)
{
    DisplayMsg("--- ARRET DU SCENARIO ---");
    return (1);
}

/* OnGetVariableName - aucune variable exportee. */
_EXTERNC int _MUXPRG OnGetVariableName(unsigned short wIndex, char *szVariable, char *szDefaultValue)
{
    return 0;
}

/* OnSetVariableValue */
_EXTERNC int _MUXPRG OnSetVariableValue(const unsigned short wIndex, const char *szVariable, const char *szValue)
{
    return 1;
}

/* OnKey - touche clavier (non utilisee). */
_EXTERNC int _MUXPRG OnKey(int lKeyValue)
{
    return 1;
}

/*  OnTimer - simulation de capteurs pour tester le scenario sans
    maquette physique (dwTime en millisecondes). */
_EXTERNC int _MUXPRG OnTimer(DWORD dwTime)
{
    char szDebug[100];

    // Toutes les 500 ms : incremente la vitesse simulee (0 a 100 -> 0 a 250 km/h)
    if ((dwTime % 500) == 0)
    {
        TestVitesse_Msg.bData[0]++;
        if (TestVitesse_Msg.bData[0] > 100)
            TestVitesse_Msg.bData[0] = 0;

        CanSendMsg(0, BUS_IS, &TestVitesse_Msg);
        sprintf(szDebug, "TX Test Vitesse: 0x%02X (%.1f km/h)",
                TestVitesse_Msg.bData[0],
                TestVitesse_Msg.bData[0] * FACTEUR_VITESSE);
        DisplayMsg(szDebug);
    }

    // Toutes les 2 s : bascule l'essuie-glace simule (normal <-> rapide)
    // Mode code sur le quartet haut de l'octet 2 : 0x40 = rapide, 0x00 = normal
    if ((dwTime % 2000) == 0)
    {
        if (((TestEssuieGlace_Msg.bData[2] >> 4) & 0x0F) == MODE_RAPIDE)
        {
            TestEssuieGlace_Msg.bData[2] = 0x00;
            DisplayMsg("TX Test Essuie-glace: NORMAL");
        }
        else
        {
            TestEssuieGlace_Msg.bData[2] = (MODE_RAPIDE << 4); // 0x40
            DisplayMsg("TX Test Essuie-glace: RAPIDE");
        }
        CanSendMsg(0, BUS_CONF, &TestEssuieGlace_Msg);
    }

    return (1);
}

/*  OnCanEvent - logique principale, appelee a chaque trame CAN recue. */
_EXTERNC int _MUXPRG OnCanEvent(tCanEvent *hCanEvent)
{
    float vitesseActuelle = 0.0f;
    char  szDebug[100];

#if DEBUG_VERBOSE
    sprintf(szDebug, "Recu ID: 0x%03X - Bus: %d - Octet0: 0x%02X",
            hCanEvent->dwIdent, hCanEvent->wBus, hCanEvent->bData[0]);
    DisplayMsg(szDebug);
#endif

    // 1. Surveillance essuie-glace (0x592) : quartet haut de l'octet 2
    if (hCanEvent->dwIdent == ID_ESSUIE_GLACE)
    {
        if (((hCanEvent->bData[2] >> 4) & 0x0F) == MODE_RAPIDE)
        {
            ModePluieIntense = 1;
            DisplayMsg("  -> Essuie-glace RAPIDE detecte");
        }
        else
        {
            ModePluieIntense = 0;
            DisplayMsg("  -> Essuie-glace normal");
        }
    }

    // 2. Surveillance vitesse (0x44D) : octet 0 x 2.5
    if (hCanEvent->dwIdent == ID_VITESSE)
    {
        vitesseActuelle = hCanEvent->bData[0] * FACTEUR_VITESSE;

        if (vitesseActuelle > SEUIL_VITESSE)
        {
            VitesseElevee = 1;
            sprintf(szDebug, "  -> Vitesse ELEVEE: %.1f km/h", vitesseActuelle);
        }
        else
        {
            VitesseElevee = 0;
            sprintf(szDebug, "  -> Vitesse normale: %.1f km/h", vitesseActuelle);
        }
        DisplayMsg(szDebug);

        // 3. Automatisation : feux de croisement si les deux conditions sont vraies
        if (VitesseElevee && ModePluieIntense)
        {
            // Ecrit 0x03 dans le quartet bas de l'octet 1, sans toucher au
            // quartet haut (reserve aux clignotants)
            CanCmd_Msg_Tx.bData[1] = (CanCmd_Msg_Tx.bData[1] & 0xF0) | PHARE_CROISEMENT;
            CanSendMsg(0, BUS_IS, &CanCmd_Msg_Tx);
            DisplayMsg("*** ACTION : Allumage Feux de croisement (Danger detecte) ***");
        }
    }

    return (1);
}

/* OnLinEvent / OnIsoEvent / OnVanEvent - bus non utilises ici. */
_EXTERNC int _MUXPRG OnLinEvent(tLinEvent *hLinEvent) { return 1; }
_EXTERNC int _MUXPRG OnIsoEvent(tIsoEvent *hIsoEvent) { return 1; }
_EXTERNC int _MUXPRG OnVanEvent(tVanEvent *hVanEvent) { return 1; }

/* OnReplayFrame - relecture de fichier (non utilisee). */
_EXTERNC int _MUXPRG OnReplayFrame(ST_PRGMUX_ONREPLAYFRAME *hOnReplay, unsigned short *pwReplayThisFrame, unsigned short *pwSuspendReplay)
{
    return 1;
}

/* OnTriggerReplay - trigger en relecture (non utilise). */
_EXTERNC int _MUXPRG OnTriggerReplay(ST_PRGMUX_ONTRIGGERREPLAY *hOnTrigger, unsigned short *wSuspendReplay)
{
    return 1;
}
