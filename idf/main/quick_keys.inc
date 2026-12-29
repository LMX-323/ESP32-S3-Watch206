// Fresh P-256 keys on both sides. The panel and watch compare the last
// four bytes of the transcript HMAC. Only the watch can authorize LAN1.
#include "mbedtls/ecdh.h"
#include "mbedtls/md.h"
static int quick_rng(void *unused,unsigned char *dst,size_t len){
    (void)unused;
    esp_fill_random(dst,len);
    return 0;
}
static bool quick_keys(const unsigned char request[77],unsigned char response[77],unsigned char material[32]){
    mbedtls_ecp_group group;
    mbedtls_ecp_point client,device;
    mbedtls_mpi priv,shared;
    mbedtls_ecp_group_init(&group);
    mbedtls_ecp_point_init(&client);mbedtls_ecp_point_init(&device);
    mbedtls_mpi_init(&priv);mbedtls_mpi_init(&shared);
    unsigned char secret_bytes[32]={0},transcript[154];
    size_t len=0;
    memcpy(response,"W206",4);
    memcpy(response+4,request+4,8);
    const mbedtls_md_info_t *md=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    bool ok=md && request[12]==4 &&
        !mbedtls_ecp_group_load(&group,MBEDTLS_ECP_DP_SECP256R1) &&
        !mbedtls_ecp_point_read_binary(&group,&client,request+12,65) &&
        !mbedtls_ecp_check_pubkey(&group,&client) &&
        !mbedtls_ecdh_gen_public(&group,&priv,&device,quick_rng,NULL) &&
        !mbedtls_ecp_point_write_binary(&group,&device,MBEDTLS_ECP_PF_UNCOMPRESSED,&len,response+12,65) && len==65 &&
        !mbedtls_ecdh_compute_shared(&group,&shared,&client,&priv,quick_rng,NULL) &&
        !mbedtls_mpi_write_binary(&shared,secret_bytes,32);
    if(ok){
        memcpy(transcript,request,77);memcpy(transcript+77,response,77);
        ok=!mbedtls_md_hmac(md,secret_bytes,32,transcript,sizeof transcript,material);
    }
    mbedtls_platform_zeroize(secret_bytes,sizeof secret_bytes);
    mbedtls_ecp_group_free(&group);
    mbedtls_ecp_point_free(&client);mbedtls_ecp_point_free(&device);
    mbedtls_mpi_free(&priv);mbedtls_mpi_free(&shared);
    return ok;
}
