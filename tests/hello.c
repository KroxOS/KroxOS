#include <windows.h>
#ifdef CON
#include <stdio.h>
int main(int c, char **v){ printf("hello from %d bit, %d args\n",(int)sizeof(void*)*8,c-1); return c>1?atoi(v[1]):0; }
#else
int WINAPI WinMain(HINSTANCE a,HINSTANCE b,LPSTR c,int d){ (void)a;(void)b;(void)c;(void)d; MessageBoxA(0,"It runs","Kanka test",0); return 0; }
#endif
