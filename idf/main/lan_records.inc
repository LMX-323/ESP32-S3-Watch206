// LAN records are length-prefixed AES-GCM ciphertext + 16-byte tag.
// Fresh watch and desktop challenges derive a per-connection traffic key.
#include "mbedtls/gcm.h"
#include "mbedtls/md.h"
#include "mbedtls/platform_util.h"
#include "esp_random.h"
static bool lan_active;
static uint32_t lan_ip,lan_mask;
static unsigned char lan_key[16],lan_random[32],lan_rx[360];
static mbedtls_gcm_context lan_gcm;
static unsigned lan_used,lan_in,lan_out;
static bool lan_ready;
static void lan_clear_peer(void){
    mbedtls_gcm_free(&lan_gcm);
    mbedtls_platform_zeroize(lan_random,sizeof lan_random);
    lan_ready=false;lan_used=lan_in=lan_out=0;
}
static bool lan_private(uint32_t addr){
    uint32_t x=ntohl(addr);
    return x>>24==10 || x>>20==0xac1 || x>>16==0xc0a8;
}
static bool lan_accept(void){
    struct sockaddr_in src;
    socklen_t n=sizeof src;
    if(getpeername(peer,(void*)&src,&n) || !lan_private(src.sin_addr.s_addr) ||
       ((src.sin_addr.s_addr^lan_ip)&lan_mask))return false;
    lan_clear_peer();
    esp_fill_random(lan_random,16);
    return send(peer,lan_random,16,0)==16;
}
static bool lan_derive(void){
    unsigned char key[32];
    memcpy(lan_random+16,lan_rx,16);
    const mbedtls_md_info_t *md=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    mbedtls_gcm_init(&lan_gcm);
    bool ok=md && !mbedtls_md_hmac(md,lan_key,16,lan_random,32,key) &&
        !mbedtls_gcm_setkey(&lan_gcm,MBEDTLS_CIPHER_ID_AES,key,256);
    mbedtls_platform_zeroize(key,sizeof key);
    return ok;
}
static bool lan_send(const char *msg,int len){
    unsigned char wire[320],iv[12]={'W'};
    if(!lan_ready || len>300 || lan_out==UINT32_MAX)return false;
    uint32_t seq=htonl(lan_out++);
    memcpy(iv+8,&seq,4);
    wire[0]=len>>8;wire[1]=len;
    if(mbedtls_gcm_crypt_and_tag(&lan_gcm,MBEDTLS_GCM_ENCRYPT,len,iv,12,wire,2,
            (const unsigned char*)msg,wire+2,16,wire+2+len))return false;
    return send(peer,wire,len+18,0)==len+18;
}
static void command(bool w,char *line);
static bool lan_receive(const char *buf,int count){
    for(int i=0;i<count;i++){
        lan_rx[lan_used++]=(unsigned char)buf[i];
        if(!lan_ready){
            if(lan_used<16)continue;
            if(!lan_derive())return false;
            lan_ready=true;lan_used=0;
            continue;
        }
        if(lan_used<2)continue;
        unsigned len=(lan_rx[0]<<8)|lan_rx[1];
        if(!len || len>335 || lan_in==UINT32_MAX)return false;
        if(lan_used<len+18)continue;
        unsigned char iv[12]={'P'},plain[336];
        uint32_t seq=htonl(lan_in++);
        memcpy(iv+8,&seq,4);
        if(mbedtls_gcm_auth_decrypt(&lan_gcm,len,iv,12,lan_rx,2,lan_rx+2+len,16,
                lan_rx+2,plain))return false;
        if(plain[len-1]!='\n')return false;
        for(unsigned j=0;j+1<len;j++)if(plain[j]<32 || plain[j]>126)return false;
        plain[len-1]=0;lan_used=0;
        authenticated=true;
        command(true,(char*)plain);
        if(peer<0)break;
    }
    return true;
}
