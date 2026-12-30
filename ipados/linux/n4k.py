import sys; sys.argv=['x','x']
exec(open('/home/user/gr.py').read().split("if __name__=='__main__' :")[0])
print({n:q(BY[n])/(1e6 if 'bytes' in n else 19.2e6) for n in ('_cs_native4k_bytes','_cs_native4k_read_ticks','_cs_native4k_hash_ticks')})
