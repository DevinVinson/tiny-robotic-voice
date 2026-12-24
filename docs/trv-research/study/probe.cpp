#include "trv/speech_engine.h"
#include "trv/chunker.h"
#include <iostream>
#include <fstream>
#include <chrono>
int main(){
 using C=trv::PhraseChunker;
 for(auto s:{std::string("The result was exactly 3."),std::string("The result was exactly 3.14 seconds."),std::string(220,'a')+".",std::string(179,'x')+"€xx"})
 std::cout<<"input "<<s.size()<<" commit "<<C::next_chunk_bytes(s,false)<<"\n";
 auto engine=trv::make_flite_engine();
 trv::VoiceSettings settings;
 std::ifstream in("text.txt");
 std::string t;
 int i=0;
 while(std::getline(in,t)){
 auto x=engine->synthesize(t,settings);
 std::ofstream("slt"+std::to_string(i++)+".raw",std::ios::binary).write((char*)x.samples.data(),x.samples.size()*2);
 }
 std::string big;
 for(int k=0;k<50;k++)big+="one two three four ";
 big+="five.";
 auto n=C::next_chunk_bytes(big,false);
 auto x=engine->synthesize(big.substr(0,n),settings);
 std::cout<<"large phrase "<<n<<" bytes -> "<<double(x.frame_count())/x.sample_rate<<" s\n";
}
