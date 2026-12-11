// the slot the plugin runs from (slot-a / slot-b) and the slot chosen for the next start
#include "apps/hmi-plugin/slot.hpp"
#include "platform/small-file/small-file.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
namespace hmi_plugin {
namespace {
char g_slotDir[128];
}
char g_slot=0;
void slotFind() {
    g_slot=0;
    char b[64]={0};
    const int fd=open(kSlotInfo,O_RDONLY);
    if(fd>=0){if(read(fd,b,sizeof(b)-1)<0)b[0]=0;close(fd);}
    const char* r=strstr(b,"running=");
    if(r&&(r[8]=='a'||r[8]=='b'))g_slot=r[8];
    if(g_slot)snprintf(g_slotDir,sizeof(g_slotDir),"%sslot-%c/",kPkgDir,g_slot);
    else snprintf(g_slotDir,sizeof(g_slotDir),"%s",kPkgDir);
}
void slotPath(const char* name,char* out,size_t size) { snprintf(out,size,"%s%s",g_slotDir,name); }
bool slotHas(char slot,const char* name) {
    char p[160];snprintf(p,sizeof(p),"%sslot-%c/%s",kPkgDir,slot,name);
    return access(p,F_OK)==0;
}
static bool readSlot(char slot, SlotRecord& state) {
    if (slotHas(slot, SLOT_INSTALLING) || !slotHas(slot, kSlotMain)) return false;
    char path[160], text[SLOT_TEXT_SIZE + 1];
    snprintf(path, sizeof(path), "%sslot-%c/" SLOT_MARK, kPkgDir, slot);
    const int mark = readSmall(path, text, sizeof(text));
    if (mark <= 0 && exists(path)) return false;
    snprintf(path, sizeof(path), "%sslot-%c/" SLOT_STATE, kPkgDir, slot);
    if (!slotRecordParse(text, readSmall(path, text, sizeof(text)), &state)) {
        if (exists(path)) return false;
        state = SlotRecord();
    }
    slotOlderProof(&state, mark > 0);
    if (slotHas(slot, SLOT_PROVEN)) state.proven = 1;
    return true;
}
bool slotProvenBefore(const char* attempt) {
    SlotRecord state;
    if (!g_slot || !readSlot(g_slot, state) || !state.proven) return false;
    // an older loader charges proven slots too: its charge for this run still needs the proof
    return !(state.strikes && attempt[0] && slotIdEqual(state.id, attempt));
}
bool slotBlocked(char slot) {
    SlotRecord state;
    if (!readSlot(slot, state)) return true;
    if (state.proven) return false;
    char path[160], text[SLOT_TEXT_SIZE + 1];
    snprintf(path, sizeof(path), "%sslot-%c/" SLOT_KEYOFF, kPkgDir, slot);
    slotForgiveKeyoff(&state, text, readSmall(path, text, sizeof(text)));
    return !slotHasRoom(&state);
}
// the slot file: a or b as aa_loader.c reads it, a when missing or unreadable
char slotSelected() {
    char p[160];snprintf(p,sizeof(p),"%sslot",kPkgDir);
    char b[16]={0};
    const int fd=open(p,O_RDONLY);
    if(fd<0)return 'a';
    const int n=read(fd,b,sizeof(b)-1);close(fd);
    for(int i=0;i<n;++i){if(b[i]=='b'||b[i]=='B')return 'b';if(b[i]=='a'||b[i]=='A')return 'a';}
    return 'a';
}
void slotChoose(char slot) {
    char path[160];
    const char selection[] = {slot, '\n', 0};
    snprintf(path, sizeof(path), "%sslot", kPkgDir);
    if (!writeFile(path, selection, 1)) return;
    const char* const files[] = {SLOT_STATE, SLOT_KEYOFF, SLOT_RETRY, SLOT_MARK, SLOT_PROVEN};
    for (unsigned i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
        char record[160];
        snprintf(record, sizeof(record), "%sslot-%c/%s", kPkgDir, slot, files[i]);
        unlink(record);
    }
    syncName(path);
}
// first line of the slot's version file (written by the installer)
void slotVersion(char slot,char* out,size_t size) {
    out[0]=0;
    char p[160];snprintf(p,sizeof(p),"%sslot-%c/version",kPkgDir,slot);
    const int fd=open(p,O_RDONLY);
    if(fd<0)return;
    const int n=read(fd,out,size-1);close(fd);
    out[n>0?n:0]=0;
    for(char* c=out;*c;++c)if(*c=='\n'||*c=='\r'){*c=0;break;}
}
// an empty mark from an older loader, still in place after an interrupted update
bool slotLegacyMark(const char* path) {
    const int fd=open(path,O_RDONLY);
    if(fd<0)return false;
    char c;
    const bool empty=read(fd,&c,1)==0;
    return close(fd)==0 && empty;
}
}
