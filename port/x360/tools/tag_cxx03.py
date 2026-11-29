#!/usr/bin/env python3
"""Prepara o leitor de cenários nativo para o C++03 disponível no XDK."""
from pathlib import Path
import re,sys
RAIZ=Path(__file__).resolve().parents[3]
def preparar():
    s=(RAIZ/'port/src/gs/stage_scale.cpp').read_text()
    s=s.replace('#include <cstdint>','''#ifdef _XBOX
typedef unsigned char uint8_t;
typedef unsigned short uint16_t;
typedef unsigned int uint32_t;
typedef int int32_t;
#define snprintf _snprintf
#else
#include <stdint.h>
#endif''')
    s=s.replace('size_t bytes, base=0, end;','size_t bytes, base, end;').replace('bool valid=true;','bool valid;').replace('const char *section="package";','const char *section;').replace('bool checkOnly=false;','bool checkOnly;')
    s=s.replace('bytes(n),end(n),marked((n+3)/4)', 'bytes(n),base(0),end(n),valid(true),section("package"),marked((n+3)/4),checkOnly(false)')
    s=s.replace('auto r=repairs.find','std::map<size_t,uint32_t>::iterator r=repairs.find')
    s=s.replace('parts.emplace_back(previous,offset)','parts.push_back(std::make_pair(previous,offset))')
    s=s.replace('std::vector<size_t> pending{word(80)};', 'std::vector<size_t> pending(1,word(80));')
    s=s.replace('std::isfinite(', 'tt_finito(')
    s=s.replace('namespace {','''namespace {
static bool tt_finito(float v) {
    uint32_t bits; std::memcpy(&bits,&v,4);
    return (bits&0x7f800000u)!=0x7f800000u;
}''',1)
    s=s.replace('std::snprintf(', 'snprintf(')
    # Cada faixa numérica tem escopo próprio, conservando a ordem da origem.
    for values,name in [('4,8,12','o'),('8,40,48,56','c'),('8,16,24','c')]:
        old=f'for(size_t {name}:{{{values}}}) {{'
        new=f'for(size_t tt_i=0;tt_i<{len(values.split(","))};tt_i++) {{ const size_t tt_val[]={{{values}}};size_t {name}=tt_val[tt_i];'
        assert old in s;s=s.replace(old,new)
    s=s.replace('for(size_t c:colliders) if(valid) collider(c);',
        'for(std::set<size_t>::const_iterator it=colliders.begin();it!=colliders.end();++it) if(valid) collider(*it);')
    s=s.replace('for(size_t c:meshes) if(p.has(c,24) && p.u(c)==0) {empty=c;break;}',
        'for(std::set<size_t>::const_iterator it=meshes.begin();it!=meshes.end();++it) if(p.has(*it,24) && p.u(*it)==0) {empty=*it;break;}')
    for expr,name,kind in [('packets','p','std::set<size_t>'),('meshes','c','std::set<size_t>'),('staticRefs[c]','z','std::vector<size_t>'),('plan.fields','p','std::vector<size_t>')]:
        old=f'for(size_t {name}:{expr}) {{'
        new=f'for({kind}::const_iterator tt_it={expr}.begin();tt_it!={expr}.end();++tt_it) {{ size_t {name}=*tt_it;'
        assert old in s;s=s.replace(old,new)
    s=s.replace('for(auto r:p.repairs) std::memcpy(p.data+r.first,&r.second,4);',
        'for(std::map<size_t,uint32_t>::const_iterator r=p.repairs.begin();r!=p.repairs.end();++r) std::memcpy(p.data+r->first,&r->second,4);')
    s=s.replace('>> parts','> > parts').replace('>> staticRefs','> > staticRefs')
    return s
if __name__=='__main__':
    out=Path(sys.argv[1]);out.parent.mkdir(parents=True,exist_ok=True);out.write_text(preparar())
