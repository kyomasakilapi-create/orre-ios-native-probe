/* ゲーム素材を含まない。32bit C→befix→ARM64の実呼出しを検証する。 */
typedef unsigned int u32;
extern void orre_abi_pos(const void *,u32),orre_abi_nrm(const void *,u32),orre_abi_tex(const void *,u32,u32);
extern void orre_abi_projection(const void *,u32),orre_abi_get_projection(void *);
extern void orre_abi_project(float,float,float,const void *,const void *,const void *,void *,void *,void *);
u32 orre_gx_abi_probe(u32 mode) {
    float matrix[4][4];
    for(u32 i=0;i<16;++i) ((float *)matrix)[i]=(float)(i+1)*0.25f;
    switch(mode) {
    case 0: orre_abi_pos(matrix,6); break;
    case 1: orre_abi_nrm(matrix,9); break;
    case 2: orre_abi_tex(matrix,30,1); break;
    case 3: orre_abi_tex(matrix,64,0); break;
    case 4: orre_abi_projection(matrix,1); break;
    case 5: orre_abi_projection(matrix,0); break;
    case 6: {
        float output[7]; orre_abi_get_projection(output);
        const float expected[7]={0,0.25f,0.75f,1.5f,1.75f,2.75f,3};
        for(u32 i=0;i<7;++i) {
            if(output[i]!=expected[i]) return 100+i;
            ((float *)0x80001000u)[i]=output[i];
        }
        break;
    }
    case 7: {
        float m[3][4]={{1,0,0,4},{0,1,0,5},{0,0,1,-1}};
        float p[7]={1,2,0.5f,3,-0.25f,4,1};
        float v[6]={10,20,100,80,0.25f,0.75f};
        float x=0,y=0,z=0;
        orre_abi_project(2,3,4,m,p,v,&x,&y,&z);
        if(x!=685 || y!=-890 || z!=7.25f) return 200;
        ((float *)0x80001100u)[0]=x; ((float *)0x80001100u)[1]=y; ((float *)0x80001100u)[2]=z;
        // 未要求の出力は書かない契約も実呼出しで通す。
        orre_abi_project(2,3,4,m,p,v,(void *)0,(void *)0,(void *)0);
        break;
    }
    default:return 999;
    }
    return 0;
}
void orre_gx_abi_tail(u32 address) { orre_abi_tex((void *)address,30,1); }
