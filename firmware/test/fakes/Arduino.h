#pragma once
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string>

constexpr int LOW=0, HIGH=1, INPUT_PULLUP=2;
inline uint32_t fakeNow=0, releaseAt=0;
inline uint32_t millis(){return fakeNow;}
inline void delay(uint32_t ms){fakeNow+=ms;}
inline int digitalRead(uint8_t){return fakeNow<releaseAt?LOW:HIGH;}
inline void pinMode(uint8_t,int){}
inline void setCpuFrequencyMhz(uint32_t){}
struct FakeSerial {
  std::string output, input;
  void begin(int){}
  int available(){return static_cast<int>(input.size());}
  int read(){char c=input.front();input.erase(0,1);return c;}
  void print(char c){output+=c;}
  void println(const char* s){output+=s;output+='\n';}
  void printf(const char* format,...){
    char buffer[512];
    va_list args;va_start(args,format);vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);
    output+=buffer;
  }
};
inline FakeSerial Serial;
