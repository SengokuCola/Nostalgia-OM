#ifndef AD_HCI27_H
#define AD_HCI27_H
/* All five initialization commands complete with a matching H4 event.
 * Command Status 0 is not completion. Never accept an unrelated opcode. */
static int hci27_command(int fd,const uint8_t *cmd,int len){
    if(write(fd,cmd,(size_t)len)!=len)return -3;
    unsigned begin=(unsigned)ad_now_ms();
    uint8_t event[258],chunk[80];
    int pos=0,other=0;
    for(int calls=0;calls<64;calls++){
        unsigned elapsed=(unsigned)ad_now_ms()-begin;
        if(elapsed>=120)break;
        struct pollfd p={fd,POLLIN,0};
        int rc=poll(&p,1,120-(int)elapsed);
        if(rc<0 && errno==EINTR)continue;
        if(rc<0 || (p.revents&(POLLERR|POLLHUP|POLLNVAL)))return -4;
        if(!rc)break;
        ssize_t n=read(fd,chunk,sizeof(chunk));
        if(n<0 && (errno==EAGAIN || errno==EINTR))continue;
        if(n<=0)return -4;
        for(int i=0;i<n;i++){
            if(!pos && chunk[i]!=4)return -5;
            event[pos++]=chunk[i];
            if(pos<3 || pos<3+event[2])continue;
            if(event[1]==14){
                if(pos<7)return -5;
                if(event[4]==cmd[1] && event[5]==cmd[2])return event[6];
            }else if(event[1]==15){
                if(pos<7)return -5;
                if(event[5]==cmd[1] && event[6]==cmd[2] && event[3])return event[3];
            }
            other=1;pos=0;
        }
    }
    return pos?-5:other?-7:-6;
}
#endif
