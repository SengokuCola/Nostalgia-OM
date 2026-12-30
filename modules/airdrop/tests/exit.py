"""Host and OM-3 ARM exit regression. Test a private copy with simulated devices."""
from pathlib import Path
import sys
base=Path(__file__).resolve().parent
work=Path(sys.argv[1]).resolve()
assert work != (base.parent/'src').resolve() and (work/'compact_font/font.h').is_file()
ui=(work/'airdrop_ui.c').read_text()
assert 'matte-black transition' not in ui
assert 'exit56(&rt,rt.terminal45?1500:15000)' in ui
assert 'rt->ctrl' not in ui[ui.index('static int rt_bringup_radio'):ui.index('static void bg_radio_start')]
assert 'rt->ctrl' not in ui[ui.index('static int unload56'):ui.index('static unsigned exit56')]
assert 'ctrl->exit_flag=1;' in ui[ui.index('static unsigned exit56'):ui.index('static int g_ui_last_stage')]
start=ui.index('static void *finish_radio56(void *arg);')
mid=ui.index('static int unload56(')
end=ui.index('static unsigned exit56')
mocks=r'''
#include <assert.h>
static unsigned blocked,release_worker,hit,started_tear,fail_mask;
static void stall(unsigned where){
    hit|=1u<<where;
    if(blocked==where)while(!__atomic_load_n(&release_worker,__ATOMIC_ACQUIRE))usleep(1000);
}
static int fake_start(struct cam_rt *rt){stall(1);return 0;}
static FILE *fake_pid(void){stall(2);return NULL;}
static int fake_flags(struct ifreq *ifr){stall(4);ifr->ifr_flags=IFF_UP;return 0;}
static int fake_down(void){stall(5);return fail_mask&16?-1:0;}
static void fake_close(int fd){if(fd==44)return;assert(fd==42 || fd==43);stall(3);}
static int fake_detach(const char *s,int f){stall(6);return 0;}
static int fake_module(const char *s,int flag){
    assert(flag==O_NONBLOCK);
    unsigned n=!strcmp(s,"brcmfmac")?7:8;
    stall(n);
    if(fail_mask&(n==7?32:64)){errno=EBUSY;return -1;}
    return 0;
}
'''
worker=ui[start:mid].replace('rt_bringup_radio(rt)','fake_start(rt)').replace('ad_bg_discover_tick(&rt->net, &g_bg_pause_req);','abort();')
part=ui[mid:end]
for a,b in [
('syscall(SYS_delete_module,name,O_NONBLOCK)','fake_module(name,O_NONBLOCK)'),
('fopen("/tmp/ap.pid", "r")','fake_pid()'),
('socket(AF_INET, SOCK_DGRAM, 0)','44'),
('ioctl(s,SIOCGIFFLAGS,&ifr)','fake_flags(&ifr)'),
('ioctl(s,SIOCSIFFLAGS,&ifr)','fake_down()'),
('umount2(', 'fake_detach('),
('close(s);','fake_close(s);'),
('close(rt->net.pfd);','fake_close(rt->net.pfd);'),
('close(rt->net.nl);','fake_close(rt->net.nl);')]:
    assert a in part
    part=part.replace(a,b)
ui=ui[:start]+mocks+worker+part+ui[end:]
ui=ui.replace('if(!notify && pthread_create(&g_bg_tid,NULL,finish_radio56,rt)!=0)', 'if(!notify && (blocked==10 || pthread_create(&g_bg_tid,NULL,finish_radio56,rt)!=0))')
checks=r'''
static void exercise_exit(void){
    assert(!rt.net.ssl && !rt.net.ssl_ctx);
    uint8_t original[248];memcpy(original,rt.saved56,248);
    uint32_t checkpoint[83]; memcpy(checkpoint,(const void*)ctrl.checkpoint,332);
    for(unsigned mode=0;mode<=13;mode++){
        unsigned stuck=mode<=8?mode:0;
        blocked=mode;hit=release_worker=fail_mask=0;
        if(mode==11)fail_mask=16|32;
        if(mode==12)fail_mask=64;
        g_bg_started=g_bg_stop_req=g_bg_pause_req=0;
        rt.exit_state=0;rt.radio_up=0;
        rt.net.pfd=42;rt.net.nl=43;
        ctrl.exit_flag=0;ctrl.log_cap=0;ctrl.log_len=0;
        rt.ui.modal_open=1;rt.ui.exiting56=0;
        rt_present(&rt);
        unsigned seq=ctrl.fb_seq;
        if(mode==13){
            g_bg_started=1;pthread_mutex_lock(&g_bg_mtx);stuck=1;
        }else if(mode!=9 && mode!=10){
            g_bg_pause_req=1;g_bg_paused=0;
            assert(!pthread_create(&g_bg_tid,NULL,bg_radio_worker,&rt));
            g_bg_started=1;
            if(mode!=1)bg_radio_pause(&rt);
        }
        unsigned start=(unsigned)ad_now_ms();
        unsigned limit=mode==5?1500:stuck?150:2000;
        unsigned rc=exit56(&rt,limit);
        unsigned elapsed=(unsigned)ad_now_ms()-start;
        assert(ctrl.exit_flag==1 && ctrl.fb_seq==seq+1 && rt.ui.exiting56);
        assert(ctrl.log_len==0 && !memcmp(checkpoint,(const void *)ctrl.checkpoint,332));
        assert(*g_mn_rep_len==332 && !memcmp((const void*)g_mn_rep_w32,"ADLOG [DONE]\nD90=",17));
        assert(rt.saved56[0]==rc && !memcmp(original+1,rt.saved56+1,28) && !memcmp(original+30,rt.saved56+30,218));
        if(stuck)assert(rc==(128|stuck) && elapsed>=limit && elapsed<limit+1800);
        else assert(rc==(mode==10?10:(9|fail_mask)));
        if(mode==5 || mode==0){
            FILE *out=fopen(mode?"timeout.bin":"normal.bin","wb");
            assert(out && fwrite((const void *)g_mn_rep_w32,1,332,out)==332 && !fclose(out));
        }
        check_pixels();
        struct airdrop_ctrl frozen;memcpy(&frozen,&ctrl,sizeof ctrl);
        if(mode==13)pthread_mutex_unlock(&g_bg_mtx);
        __atomic_store_n(&release_worker,1,__ATOMIC_RELEASE);
        if(mode!=10 && mode!=13)assert(!pthread_join(g_bg_tid,NULL));
        assert(!memcmp(&frozen,&ctrl,sizeof ctrl));
        if(stuck && mode!=13)assert((hit&(1u<<stuck)) && !(hit>>(stuck+1)));
        if(mode==11)assert(!(hit&(1u<<8)));
        if(mode==0 || mode==9)assert((hit&508)==508);
        printf("EXIT case=%u stage=%u elapsed=%u ms handoff=1 result=kept\n",mode,rc,elapsed);
    }
    puts("EXIT_OK paused worker, all stalls, no worker, spawn error, busy drivers, held lock");
}
'''
(work/'exit_ui.c').write_text(ui)
data=(base/'test_upload_ui.c').read_text().replace('"airdrop_ui.c"', '"exit_ui.c"')
assert data.count('    g_mn_rep_w32=NULL;')==1
data=data.replace('int main(void) {',checks+'\nint main(void) {')
data=data.replace('    g_mn_rep_w32=NULL;','    exercise_exit();\n    g_mn_rep_w32=NULL;')
(work/'exit_test.c').write_text(data)
