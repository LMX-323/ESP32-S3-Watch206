// Pipe a 25 Hz B14 CSV into this host tool. The watch's daily counter runs
// continuously. Here its filter and step history start empty at the first row.
#include "daily.h"
#include <stdio.h>
#include <string.h>

int main(void){
    char line[1024];
    if(!fgets(line,sizeof line,stdin)) return 1;
    line[strcspn(line,"\r\n")]=0;
    if(strcmp(line,"seq,ms,ax,ay,az,gx,gy,gz,steps,mark,touches,x,y,fps,heap,battery,rev,hz,threshold,filter,gap,motion")){
        fprintf(stderr,"Expected the B14 CSV header.\n");
        return 1;
    }
    motion_state m;
    motion_reset(&m);
    unsigned frames=0,first=0,prev=0,last_seq=0,total=0,run_start=0;
    int panel=0;
    while(fgets(line,sizeof line,stdin)){
        unsigned seq,ms,added;
        int x,y,z,hz;
        if(sscanf(line,"%u,%u,%d,%d,%d,%*d,%*d,%*d,%d,%*d,%*d,%*d,%*d,%*d,%*d,%*d,%*d,%d",
                  &seq,&ms,&x,&y,&z,&panel,&hz)!=7 || hz!=25){
            fprintf(stderr,"Expected 25 Hz data at row %u.\n",frames+2);
            return 1;
        }
        if(!frames)first=ms;
        else if(seq!=last_seq+1 || ms-prev>160 || ms==prev){
            fprintf(stderr,"Discontinuous data at row %u. Check the export.\n",frames+2);
            return 1;
        }
        prev=ms;
        last_seq=seq;
        frames++;
        motion_feed(&m,ms,x,y,z,&added);
        if(m.gait.run==1 && m.gait.last_peak==ms)run_start=ms;
        if(added){
            total+=added;
            printf("t=%7.3fs  +%u  daily=%u  first_peak=%.3fs  seq=%u\n",
                   (ms-first)/1000.,added,total,(run_start-first)/1000.,seq);
        }
    }
    if(!frames || ferror(stdin))return 1;
    printf("frames=%u duration=%.3fs daily_replay=%u debug_last=%d\n",
           frames,(prev-first)/1000.,total,panel);
    return 0;
}
