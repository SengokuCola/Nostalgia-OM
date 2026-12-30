#ifndef AD_REPORT_WIRE_H
#define AD_REPORT_WIRE_H
static int ad7_print(char *out, const char *tag, int version, uint8_t raw[252]) {
    const unsigned at=248;
    int pos=snprintf(out,32,"ADLOG [%s]\nD%d=",tag,version);
    if (pos<0 || pos>17) return -1;
    uint32_t crc=(uint32_t)crc32(crc32(0,(const uint8_t *)out,pos),raw,at);
    memcpy(raw+at,&crc,4); /* target is little-endian */
    static const char alphabet[] =
        "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
        "!#$%&()*+-;<=>?@^_`{|}~";
    _Static_assert(sizeof(alphabet)==86,"base85 alphabet");
    for (unsigned j=0;j<252;j+=4) {
        uint32_t v=((uint32_t)raw[j]<<24) | ((uint32_t)raw[j+1]<<16) |
                   ((uint32_t)raw[j+2]<<8) | raw[j+3];
        for (int i=4;i>=0;i--) { out[pos+i]=alphabet[v%85]; v/=85; }
        pos+=5;
    }
    memset(out+pos,' ',332-pos);
    out[332]=0;
    return 332;
}

#endif
