from PIL import Image
f=open('/home/user/qrig/f.raw','rb'); w,h=map(int,f.readline().split()); d=f.read()
i=Image.frombytes('RGBX',(w,h),d).convert('RGB'); b,g,r=i.split(); i=Image.merge('RGB',(b,g,r)); print(w,h,i.getbbox()); i.resize((w//4,h//4)).save('/home/user/qrig/f.png')
