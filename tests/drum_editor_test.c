/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio) */
/* Both kit controls and event edits through actual DSP/UI/project paths.
 * Fork (2026-11-30): SID KIT is the only kit. The checks of the 909's and the 808's own circuits are gone; the
 * controls, the hit edits, the storage and the order of the drums are checked on the SID kit. */
#define RECORDING_NO_MAIN 1
#include "recording_test.c"
static void kit(void)
{
    midi_test_reset();set_engine_of(TSEL,ENGI_DRUM);apply_preset_to(TSEL,0);TSEL->engine=TSEL->eng_req;panic_req=0;song.master_q12=4096;
}
static void scope(uint32_t sc)
{ui.home=0;for(uint32_t i=0;i<NPAGES;i++)if(PAGES[i].scope==sc){ui.page=(uint8_t)i;break;}ui.force=1;}
static uint32_t active_count(void)
{uint32_t n=0;for(uint32_t i=0;i<NVOICE;i++)n+=TSEL->v[i].active;return n;}
static int32_t audio(uint32_t blocks)
{
    int32_t out[2*CTL],peak=0;
    for(uint32_t b=0;b<blocks;b++){mix_block(out,CTL);for(uint32_t i=0;i<2*CTL;i++){int32_t a=out[i]<0?-out[i]:out[i];if(a>peak)peak=a;}}
    return peak;
}
/* the SID kit's chip voice that took drum `sound` last (sounding, or waiting for a fade); 0: none */
static const dsk_ch_t *sid_voice(uint32_t sound)
{
    dsk_part_t *K=dsk_of(TSEL);const dsk_ch_t *best=0;
    for(uint32_t k=0;K && k<DSK_NCH;k++){
        const dsk_ch_t *c=&K->ch[k];
        if(c->age && (c->restart?c->next.sound:c->sound)==sound && (!best || c->age>best->age))best=c;
    }
    return best;
}
static int32_t sid_tune(uint32_t sound){const dsk_ch_t *c=sid_voice(sound);return !c?0:c->restart?c->next.tune:c->tune;}
static int32_t sid_length(uint32_t sound){const dsk_ch_t *c=sid_voice(sound);return !c?0:c->restart?c->next.length:c->length;}
static uint32_t blocks_until_free(void)
{uint32_t n=0;while(active_count() && n<FS*4/CTL){audio(1);n++;}return n;}
static int voices_sid(void)
{
    int bad=0;
    for(uint32_t sound=0;sound<16u;sound++){
        kit();trk_note_on(TSEL,drum_sound_note(TSEL,sound),110);
        int32_t peak=audio(FS/CTL);
        audio(FS*5/CTL);
        bad+=check("each SID kit drum sounds, stays bounded and frees its voice",peak>30 && peak<32768 && !active_count());
    }
    kit();for(uint32_t i=0;i<16u;i++)trk_note_on(TSEL,drum_sound_note(TSEL,i),127);
    bad+=check("the whole kit plays on one voice of the shared budget",active_count()==1 && audio(128)>30);
    kit();for(uint32_t tr=0;tr<NPART;tr++){set_engine_of(&trk[tr],ENGI_DRUM);apply_preset_to(&trk[tr],0);trk[tr].engine=trk[tr].eng_req;trk_note_on(&trk[tr],36,110);trk_note_on(&trk[tr],38,110);}panic_req=0;
    uint32_t total=0;int32_t peak=audio(128);for(uint32_t tr=0;tr<NPART;tr++)for(uint32_t v=0;v<NVOICE;v++)total+=trk[tr].v[v].active;
    bad+=check("four independent SID kit parts take one voice each and render together",total==NPART && peak>30 && peak<32768);
    return bad;
}
static int controls(void)
{
    int bad=0;kit();scope(SC_DRUM);ui.drum_sound=D9_SD;
    trk_note_on(TSEL,38,100);int32_t base=sid_tune(D9_SD);
    drum_sound_edit(1,12);trk_note_on(TSEL,38,100);int32_t octave=sid_tune(D9_SD);
    bad+=check("sound tune transposes the same snare by an octave",base==65536 && octave>base*2-base/50 && octave<base*2+base/50 && TSEL->v[0].note==38);
    drum_event_pitch=-12;trk_note_on(TSEL,38,100);drum_event_pitch=0;
    bad+=check("individual pitch offsets combine with sound tune without changing instrument",sid_tune(D9_SD)==base && TSEL->v[0].note==38 && drum_patch_of(0)->c[D9_SD][0]==12);
    kit();drum_event_length=FS/20;trk_note_on(TSEL,46,110);drum_event_length=0;uint32_t cut=blocks_until_free();
    kit();trk_note_on(TSEL,46,110);uint32_t natural=blocks_until_free();
    bad+=check("an edited hit length ends the open hat sooner than its natural decay",cut && natural<FS*4/CTL && cut<natural);
    kit();trk_note_on(TSEL,36,110);audio(FS/100/CTL);
    bad+=check("ordinary one-shot hits retain their natural decay",active_count()==1);
    kit();scope(SC_DRUM);ui.drum_sound=D9_LT;page_over=0;
    for(uint32_t i=0;i<NPAGES;i++)if(PAGES[i].scope==SC_DRUM && PAGES[i].id[1]==4)ui.page=i;
    drum_sound_edit(1,-127);
    bad+=check("low/mid/high tom levels remain independent",drum_patch_of(0)->c[D9_LT][3]==127 && !drum_patch_of(0)->c[D9_MT][3] && !drum_patch_of(0)->c[D9_HT][3]);
    return bad;
}
static int edits_and_store(void)
{
    int bad=0;kit();scope(SC_DRUMHIT);ui.drum_sound=D9_BD;cursor_set(3);
    TSEL->step[3]=(step_t){{0},0,ST_NOTE,0,100,3,2,0};
    drum_hit_edit(2,7);uint32_t i=drum_hit_selected();recorded_note_t hit=recording[i];
    bad+=check("grid pitch edit retains the kick, snare and their velocities",i<RECORD_MAX && recorded_note(&hit)==36 && hit.pitch==7 && !drum_patch_of(0)->c[D9_BD][0] && TSEL->step[3].hit==3);
    step_history_end();step_history_finish();drum_hit_edit(3,-8);step_history_end();step_history_finish();
    bad+=check("hit length is an independent half step",recording[i].length && recording[i].duration*(1u<<(recording[i].owner>>5))==RECORD_UNIT/2);
    bad+=check("hit undo restores pitch and natural length",step_history_apply(0) && recording[i].pitch==7 && !recording[i].length);
    bad+=check("hit redo restores the length override",step_history_apply(1) && recording[i].length);
    settings_preview=1;notes_preview();audition_tick(1);
    /* (the SID kit keeps a hit's length on its chip voice, not in the part's voice) */
    bad+=check("hit preview retains edited pitch and duration",TSEL->v[0].note==36 && TSEL->v[0].s[4]==7 && sid_length(D9_BD)>0);audition_stop();settings_preview=0;
    drum_hit_delete();step_history_end();step_history_finish();
    bad+=check("deleting one edited hit retains its neighboring manual snare",!recording[i].vel && TSEL->step[3].hit==2);
    bad+=check("hit deletion undo restores the original event and neighbors",step_history_apply(0) && recording[i].pitch==7 && recording[i].length && TSEL->step[3].hit==3);
    recording_restore_note(TSEL,1,(recorded_note_t){.on=32000, .duration=32768, .note7=36, .vel=80, .owner=(uint8_t)recording_owner(TSEL), .step=3, .pitch=-4, .length=1});
    drum_hit_jog(1);uint32_t second=drum_hit_selected();drum_hit_edit(2,1);
    bad+=check("SELECT can edit a repeated hit without changing the first hit",second==1 && recording[1].pitch==-3 && recording[i].pitch==7);
    step_history_end();step_history_finish();recording_remove(TSEL,1);ui.note_pick=(uint16_t)(i+1);ui.note_identity=recording[i];ui.note_generation=recording_generation;
    drum_patch_of(0)->c[D9_BD][0]=5;drum_patch_of(0)->c[D9_LT][3]=19;
    project_capture(&proj_scratch);project_store_t wire;project_t decoded;
    int ok=proj_pack(&wire,&proj_scratch) && proj_import(&decoded,&wire,sizeof wire);
    bad+=check("project roundtrip keeps sound settings, instrument, pitch and length",ok && decoded.drum[0].c[D9_BD][0]==5 && decoded.drum[0].c[D9_LT][3]==19 && recorded_note(&decoded.recording[0])==36 && decoded.recording[0].pitch==7 && decoded.recording[0].length);
    bad+=check("new bank schema fits existing atomic flash copies",BANK_STORE_SIZE<=27904u && bank_pack(proj_wire_u.raw,&proj_scratch,1) && bank_valid(proj_wire_u.raw,BANK_STORE_SIZE));
    TSEL->engine=ENGI_DRUM;TSEL->eng_req=ENGI_DRUM;song.playing=0;
    bad+=check("general drum preset stores its own sound controls",up_store(0,"OWN KIT")==3 && (memset(drum_patch,0,sizeof drum_patch),!up_load(0)) && drum_patch_of(0)->c[D9_BD][0]==5 && drum_patch_of(0)->c[D9_LT][3]==19);
    template_save();memset(drum_patch,0,sizeof drum_patch);template_load();
    bad+=check("template restores the edited drum kit",drum_patch_of(0)->c[D9_BD][0]==5 && drum_patch_of(0)->c[D9_LT][3]==19);
    return bad;
}
static int order_and_lanes(void)
{
    int bad=0;
    kit();scope(SC_DRUMHIT);recording_clear(TSEL);drum_pick(drum_sound_step(TSEL,0,-99));
    uint32_t n=drum_sound_count(TSEL),seen=0,lane=0,ok=ui.drum_sound==D9_BD;
    for(uint32_t k=0;k<n;k++){
        uint32_t s=ui.drum_sound,l=drum_lane(drum_sound_note(TSEL,s));
        ok&=!((seen>>s)&1u) && l>=lane && ui.lane==l;seen|=1u<<s;lane=l;
        drum_hit_edit(1,1);
    }
    bad+=check("KNOB 2 walks every drum once, lane by lane in the black keys' order",ok && n==16u && seen==(1u<<n)-1u);
    drum_pick(D9_LT);drum_hit_edit(1,1);
    bad+=check("the toms sit together, low to high",ui.drum_sound==D9_MT && ui.lane==DV_TOM && (drum_hit_edit(1,1),ui.drum_sound==D9_HT));
    for(uint32_t k=0;k<27u;k++)if(key_black(k) && key_place(k)==DV_RIM)grid_keys(1u<<k);
    bad+=check("a lane key picks its lane's own drum and lights its lane",ui.drum_sound==D9_RS && ui.lane==DV_RIM);
    kit();scope(SC_DRUMHIT);recording_clear(TSEL);cursor_set(5);
    TSEL->step[5]=(step_t){{41,50},2,ST_NOTE,0,100,1u<<DV_TOM,0,0};
    drum_pick(D9_LT);int lt=step_sound_note(TSEL,&TSEL->step[5],D9_LT)==41;
    drum_pick(D9_MT);int mt=step_sound_note(TSEL,&TSEL->step[5],D9_MT)==DRUM_LANE_NOTE[DV_TOM];
    bad+=check("each tom of a step is told apart",lt && mt && step_sound_note(TSEL,&TSEL->step[5],D9_HT)==50 && step_sound_note(TSEL,&TSEL->step[5],D9_BD)<0);
    TSEL->step[5]=(step_t){{0},0,ST_NOTE,0,100,1u<<DV_BELL,0,0};drum_pick(D9_RD);
    bad+=check("the bell lane's hit is the bell, not the cymbal",step_sound_note(TSEL,&TSEL->step[5],D9_RD)==DRUM_LANE_NOTE[DV_BELL] && step_sound_note(TSEL,&TSEL->step[5],D9_CR)<0);
    drum_hit_key(0);
    bad+=check("a white key clears the bell's grid hit",!TSEL->step[5].hit && !TSEL->step[5].n);
    step_history_end();step_history_finish();
    return bad;
}
static int capacity_and_controls(void)
{
    int bad=0;kit();
    project_capture(&proj_scratch);
    bank_p16=bank_wide=0;                     /* (a FUN record on its own: four parts of eight banks, 32 owners) */
    for(uint32_t i=0;i<RECORD_MAX;i++){
        proj_scratch.recording[i]=(recorded_note_t){.on=(uint16_t)(i*61u), .duration=(uint16_t)(65535u-i), .note7=(uint8_t)(36+i%48), .vel=(uint8_t)(1+i%127), .owner=(uint8_t)((i%8)<<5), .step=(uint8_t)(i%64), .pitch=(int8_t)((int32_t)(i%49)-24), .length=(uint8_t)(i&1)};
        recorded_set_owner(&proj_scratch.recording[i],proj_owner_id(i%32));
    }
    for(uint32_t t=0;t<NPART;t++)for(uint32_t i=0;i<16;i++){int8_t *c=proj_scratch.drum[t].c[i];c[0]=(int8_t)((i+t)%2?24:-24);c[1]=(int8_t)((i+t)%2?63:-64);c[2]=-c[1]-1;c[3]=(int8_t)(i%2?127:0);}
    project_store_t wire;project_t decoded;
    int ok=proj_pack(&wire,&proj_scratch) && proj_import(&decoded,&wire,sizeof wire);uint32_t at=0;
    if(ok)for(uint32_t o=0;o<32;o++)for(uint32_t i=0;i<RECORD_MAX;i++)if(recorded_owner(&proj_scratch.recording[i])==proj_owner_id(o))ok&=!memcmp(&decoded.recording[at++],&proj_scratch.recording[i],sizeof(recorded_note_t));
    bad+=check("all 1024 hits retain full timing, instrument, velocity, owner, pitch and length",ok && at==RECORD_MAX && !memcmp(decoded.drum,proj_scratch.drum,sizeof decoded.drum));
    memset(proj_scratch.recording,0,sizeof proj_scratch.recording);
    for(uint32_t i=0;i<RECORD_MAX;i++){
        proj_scratch.recording[i]=(recorded_note_t){.on=0, .duration=65535, .note7=36, .vel=127, .owner=255, .step=63, .pitch=24, .length=1};
        recorded_set_owner(&proj_scratch.recording[i],proj_owner_id(31));   /* (track 4, bank 8) */
    }
    bad+=check("one bank can still hold all 1024 events",proj_pack(&wire,&proj_scratch) && proj_import(&decoded,&wire,sizeof wire) && recorded_owner(&decoded.recording[1023])==proj_owner_id(31) && recorded_exponent(&decoded.recording[1023])==7u && decoded.recording[1023].pitch==24);
    for(uint32_t sound=11;sound<16;sound++){
        kit();drum_patch_of(0)->c[sound][0]=12;uint32_t note=drum_sound_note(TSEL,sound);int32_t st;drum_gm(TSEL->p,note,&st);
        trk_note_on(TSEL,note,100);
        bad+=check("congas, clave and maraca have their own sound controls",drum_sound_of(TSEL,note)==sound && sid_tune(sound)==(int32_t)dr_pow2((st+12)*16) && audio(64)>30);
    }
    return bad;
}
int main(void)
{
    int bad=voices_sid()+controls()+edits_and_store()+capacity_and_controls()+order_and_lanes();
    printf("DRUM EDITOR: %s\n",bad?"FAILED":"all passed");return bad!=0;
}
