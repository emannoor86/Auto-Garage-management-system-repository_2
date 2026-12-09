const $ = id => document.getElementById(id);
async function api(path, options={}) {
  const res = await fetch('/api'+path,{credentials:'same-origin',headers:{'Content-Type':'application/json',...(options.headers||{})},...options});
  let data={}; try{data=await res.json()}catch{}
  if(!res.ok) throw new Error(data.error||'Request failed');
  return data;
}
function showApp(user){
  $('loginCard').classList.add('hidden'); $('app').classList.remove('hidden'); $('logout').classList.remove('hidden');
  $('hello').textContent='Hello, '+user.full_name; $('role').textContent=user.role.replaceAll('_',' ');
  $('roleCard').textContent=user.role.replaceAll('_',' ');
  const isManager=['garage_owner','service_manager'].includes(user.role);
  $('customerForm').classList.toggle('hidden',!isManager);
  $('permissionText').textContent=isManager?'You can view and manage customer records.':'You can view customer records. Changes are restricted by your role.';
  loadCustomers();
}
async function loadCustomers(){
  try{
    const q=encodeURIComponent($('search').value||''); const rows=await api('/customers?q='+q);
    $('customers').innerHTML=rows.map(c=>`<tr><td>${escapeHtml(c.full_name)}</td><td>${escapeHtml(c.phone)}</td><td>${escapeHtml(c.email||'—')}</td><td>${escapeHtml(c.address||'—')}</td></tr>`).join('')||'<tr><td colspan="4">No customer records yet.</td></tr>';
  }catch(e){$('customerMessage').textContent=e.message}
}
function escapeHtml(v){return String(v).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));}
$('loginForm').addEventListener('submit',async e=>{
 e.preventDefault(); $('loginError').textContent='';
 try{await api('/login',{method:'POST',body:JSON.stringify({username:$('username').value,password:$('password').value})});const u=await api('/me');showApp(u);}
 catch(err){$('loginError').textContent=err.message;}
});
$('logout').addEventListener('click',async()=>{try{await api('/logout',{method:'POST'});}finally{location.reload();}});
$('customerForm').addEventListener('submit',async e=>{
 e.preventDefault();$('customerMessage').textContent='';
 try{await api('/customers',{method:'POST',body:JSON.stringify({full_name:$('cname').value,phone:$('phone').value,email:$('email').value,address:$('address').value})});$('customerForm').reset();$('customerMessage').textContent='Customer saved.';loadCustomers();}
 catch(err){$('customerMessage').textContent=err.message;}
});
$('search').addEventListener('input',loadCustomers);
(async()=>{try{const u=await api('/me');showApp(u);}catch{}})();
