#pragma once
#include "Arduino.h"
#define FILE_WRITE 1
extern std::map<std::string,std::string> sdf; extern bool sdok;
struct File{ std::string n; size_t p=0; bool ok=false,dir=false; char nm[16];
 operator bool(){return ok;} int read(){return p<sdf[n].size()?(unsigned char)sdf[n][p++]:-1;} int available(){return sdf[n].size()-p;}
 size_t write(uint8_t c){if(ok)sdf[n]+=(char)c;return 1;} void close(){ok=false;} void seek(int){} char*name(){strcpy(nm,n.c_str());return nm;}
 bool isDirectory(){return false;} unsigned long size(){return sdf[n].size();}
 File openNextFile(){File f;auto it=sdf.begin();std::advance(it,std::min(p,sdf.size()));p++;if(it!=sdf.end()){f.n=it->first;f.ok=true;}return f;} };
struct SDC{ bool begin(int){return sdok=true;} bool exists(const char*f){return sdok&&sdf.count(f);} bool remove(const char*f){return sdf.erase(f);}
 File open(const char*f,int m=0){File x;x.n=f;if(!sdok)return x; if(*f=='/'){x.ok=x.dir=true;return x;} if(m)sdf[f]; x.ok=sdf.count(f);return x;} };
extern SDC SD;
