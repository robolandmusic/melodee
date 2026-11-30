/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio) */
#define PERSISTENCE_TEST_NO_MAIN
#include "persistence_test.c"
int main(void)
{
    int bad=0; reset(); up_boot();
    bad+=check("engine and native collection IDs remain unchanged",NENGINES==23 && ENGI_JUNO==22 && ENGI_MIDI==21 && !eng_ok(20) && USER_GENERAL==16 && USER_NATIVE_FM==17 && USER_NATIVE_CZ==18 && ENGI_PROPHET==19 && USER_NATIVE_P5==20);
    const uint8_t retired[]={2,5,6,7,9,11};
    for(uint32_t j=0;j<NELEM(retired);j++) {
        uint32_t e=retired[j];
        bad+=check("retired engine absent from browser and DSP resources",!eng_ok(e) && !ENGINES[e]->npresets && !eng_state_size(e));
        favorite_set(e,3,1);
        set_engine_of(TSEL,e);
        TSEL->preset=3;
        for(uint32_t k=0;k<8;k++)TSEL->p[P_E0+k]=(int16_t)(17+k);
        project_capture(&proj_scratch);
        static project_t saved;
        saved=proj_scratch;
        bad+=check("old project keeps retired identity, preset and edit values",!project_restore_runtime(&saved) && TSEL->eng_req==e && TSEL->preset==3 && !memcmp(TSEL->p+P_E0,saved.t[song.sel].p+P_E0,16));
        bad+=check("retired general user patch remains identified by its original engine",!up_store(j,"RETIRED") && up_engine(j)==e);
        int16_t values[P_COUNT];up_values(up_rec(j),values);
        bad+=check("retired user patch retains all native edit values",!memcmp(values+P_E0,TSEL->p+P_E0,16));
        bad+=check("retirement does not clear existing favorite identifiers",favorite_has(e,3));
    }
    for(uint32_t k=0;k<NENG_SHOWN;k++)bad+=check("browser lists only available engines",eng_ok(eng_vis(k)));
    {   /* fork: JUNO (22) is past the user-preset namespaces (16..20): its sounds must still save and load everywhere */
        static project_t saved; int16_t want[P_COUNT]; song_sound_t sound;
        set_engine_of(TSEL,ENGI_JUNO);apply_preset_to(TSEL,25);
        bad+=check("fork: JUNO is listed last and LEAD I loads 8 foot with the VCA a GATE",eng_vis(NENG_SHOWN-1u)==ENGI_JUNO &&
            !strcmp(ENG_JUNO.presets[25].name,"LEAD I") && TSEL->p[P_JRANGE]==1 && TSEL->p[P_JVCA]==1);
        bad+=check("fork: RANGE, VCA and CHORUS are JUNO's alone",param_desc_of(ENGI_JUNO,P_JRANGE)->max==2 && param_desc_of(ENGI_JUNO,P_JVCA)->max==1 &&
            param_desc_of(ENGI_JUNO,P_JCHO)->max==3 && param_desc_of(ENGI_JUNO,P_FM2_SUS)==&TP[P_FM2_SUS] && param_desc_of(ENGI_JUNO,P_FM2_LEVEL)==&TP[P_FM2_LEVEL] &&
            param_desc_of(ENGI_FM6,P_JRANGE)==&TP[P_JRANGE] && param_desc_of(ENGI_FM6,P_JVCA)==&TP[P_JVCA] && param_desc_of(ENGI_FM6,P_JCHO)==&TP[P_JCHO]);
        apply_preset_to(TSEL,0);
        bad+=check("fork: STRINGS brings chorus II, LEAD I turns it off",TSEL->p[P_JCHO]==2 && (apply_preset_to(TSEL,25),TSEL->p[P_JCHO]==0));
        TSEL->p[P_JRANGE]=2;TSEL->p[P_JCHO]=3;TSEL->p[P_E4]=77;TSEL->p[P_E7]=3;memcpy(want,TSEL->p,sizeof want);
        bad+=check("fork: a JUNO user preset saves",!up_store(20,"MY JUNO") && up_used(20) && up_engine(20)==ENGI_JUNO);
        song_sound_capture(&sound,TSEL,"JUNO");
        bad+=check("fork: a JUNO sound is a valid song or pattern preset",song_sound_valid(&sound));
        project_capture(&proj_scratch);saved=proj_scratch;
        set_engine_of(TSEL,ENGI_FM6);
        bad+=check("fork: a JUNO user preset loads with its RANGE, VCA, CHORUS and EDIT values",!up_load(20) && TSEL->eng_req==ENGI_JUNO &&
            TSEL->p[P_JRANGE]==2 && TSEL->p[P_JVCA]==1 && TSEL->p[P_JCHO]==3 && !memcmp(TSEL->p+P_E0,want+P_E0,16));
        set_engine_of(TSEL,ENGI_FM6);
        bad+=check("fork: a project with a JUNO track restores it",!project_restore_runtime(&saved) && TSEL->eng_req==ENGI_JUNO &&
            TSEL->preset==25 && TSEL->p[P_JRANGE]==2 && TSEL->p[P_JVCA]==1 && TSEL->p[P_JCHO]==3 && !memcmp(TSEL->p+P_E0,want+P_E0,16));
    }
    printf("Engine retirement test %s\n",bad?"FAILED":"passed");return !!bad;
}
