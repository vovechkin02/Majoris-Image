"""Compare extracted gain reconstruction routines from baseline and candidate trees."""
import pathlib
import subprocess
import sys
import tempfile


def extract(root, suffix):
    """Extract unchanged dependencies and the actual modified arithmetic blocks."""
    worker = pathlib.Path(root) / 'src/worker'
    apple = (worker / 'apple-gain-map.c').read_text()
    color = (worker / 'color-profile.c').read_text()
    a = apple[apple.index('static double\nlinear_sample'):apple.index('/** Obtains the bounded legacy')]
    sample = color[color.index('static float\nsample_at'):color.index('/** Builds an extended')]
    gain = color[color.index('static double\ngain_linear_sample'):color.index('/** Creates the linear gain')]
    block = color[color.index('            size_t count = (size_t)base->width'):color.index('\n        }\n    }\n    if (status == 0)', color.index('            size_t count = (size_t)base->width'))]
    return (a.replace('apply_apple_gain(', 'apple_' + suffix + '(') + sample + gain +
            '\nint named_' + suffix + '(Image *base, unsigned int transfer, unsigned int primaries) {\nint status = 0;\n' + block + '\nreturn status;\n}\n')


def main():
    """Compile and run exact comparisons with the actual arithmetic and ownership code."""
    old, new = sys.argv[1:3]
    with tempfile.TemporaryDirectory() as directory:
        tmp = pathlib.Path(directory)
        prefix = '#include <math.h>\n#include <stdlib.h>\n#include <string.h>\n#include "decode-private.h"\n'
        for root, suffix in ((old, 'old'), (new, 'new')):
            (tmp / (suffix + '.c')).write_text(prefix + extract(root, suffix))
        (tmp / 'main.c').write_text(prefix + r'''
#include <stdio.h>
#include <assert.h>
int check_dimensions(uint32_t w,uint32_t h) {return !w || !h || w>8192 || h>8192 || (uint64_t)w*h>MAX_PIXELS;}
int apple_old(Image*,const uint8_t*,size_t,uint32_t,uint32_t,double);
int apple_new(Image*,const uint8_t*,size_t,uint32_t,uint32_t,double);
int named_old(Image*,unsigned int,unsigned int);
int named_new(Image*,unsigned int,unsigned int);
int main(void) {
    unsigned cases=0; size_t total=0;
    uint8_t map[77]; for(size_t i=0;i<sizeof map;i++) map[i]=(uint8_t)(i*73);
    unsigned transfers[]={1,8,13,14,15,16,18};
    for(unsigned depth=8;depth<=32;depth*=2) {
        for(unsigned t=0;t<7;t++) for(unsigned p=0;p<3;p++) for(unsigned mode=0;mode<2;mode++) {
            if(mode && t>2) continue;
            Image a={.width=257,.height=19,.storage_depth=depth,.transfer=transfers[t]}, b=a;
            size_t n=(size_t)a.width*a.height*4, bytes=n*depth/8;
            a.pixels=malloc(bytes); b.pixels=malloc(bytes); assert(a.pixels&&b.pixels);
            for(size_t i=0;i<n;i++) {
                unsigned v=(unsigned)(i*197+31)%65536;
                if(depth==8) a.pixels[i]=(uint8_t)v;
                else if(depth==16) ((uint16_t*)a.pixels)[i]=(uint16_t)v;
                else ((float*)a.pixels)[i]=v/65535.0f;
            }
            memcpy(b.pixels,a.pixels,bytes);
            uintptr_t candidate_storage = (uintptr_t)b.pixels;
            unsigned primaries=(unsigned[]){1,9,12}[p];
            int x=mode?apple_old(&a,map,11,7,7,p*3.25):named_old(&a,transfers[t],primaries);
            int y=mode?apple_new(&b,map,11,7,7,p*3.25):named_new(&b,transfers[t],primaries);
            assert(x==0&&y==0); assert(!memcmp(a.pixels,b.pixels,n*4));
            if (depth == 32) {
                assert((uintptr_t)b.pixels == candidate_storage);
            }
            unsigned char *ap=a.pixels,*bp=b.pixels; a.pixels=b.pixels=NULL;
            assert(!memcmp(&a,&b,sizeof a)); free(ap);free(bp); cases++;total+=n*4;
        }
    }
    printf("PASS %u cases, %zu exact pixel bytes\n",cases,total);
}
''')
        for opt in ('0', '2', '3'):
            exe = tmp / 'check'
            subprocess.run(['cc', '-std=c11', '-O'+opt, '-Wall', '-Wextra', '-Werror', '-I', str(pathlib.Path(new).resolve() / 'src/worker'), str(tmp/'old.c'), str(tmp/'new.c'), str(tmp/'main.c'), '-lm', '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    main()
