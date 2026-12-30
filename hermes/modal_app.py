import modal, os, subprocess, time, socket, asyncio
import httpx, websockets
from starlette.applications import Starlette
from starlette.responses import Response
from starlette.routing import Route, WebSocketRoute
from starlette.websockets import WebSocketDisconnect
app=modal.App('hermes-agent')
image=modal.Image.from_registry('nousresearch/hermes-agent:v1.1.2').dockerfile_commands(['ENTRYPOINT []','CMD []','RUN python3 -m ensurepip --upgrade && python3 -m pip install -q starlette httpx websockets'])
secret=modal.Secret.from_dict({'FREEAI_API_KEY':os.environ.get('FREEAI_API_KEY',''),'HERMES_DASHBOARD_PASSWORD':os.environ.get('HERMES_DASHBOARD_PASSWORD','')})
started=False
def setup():
 global started
 if started:return
 started=True
 os.makedirs('/tmp/hermes',exist_ok=True);os.chmod('/tmp/hermes',0o777)
 pw=os.environ['HERMES_DASHBOARD_PASSWORD']
 open('/tmp/hermes/config.yaml','w').write(f"""model:\n  default: auto/coding:free\n  provider: custom\n  base_url: https://www.freeai.com/api/v1\n  key_env: FREEAI_API_KEY\nwebapp:\n  enabled: true\n  host: 127.0.0.1\n  port: 9120\n  public_url: https://seedeey--hermes-agent-serve.us-east.modal.run\ndashboard:\n  basic_auth:\n    username: rookiecrypt\n""")
 env=dict(os.environ,HERMES_HOME='/tmp/hermes',API_SERVER_ENABLED='true',API_SERVER_KEY=pw+'-hermes-api-server-key-2026',HERMES_DASHBOARD_BASIC_AUTH_USERNAME='rookiecrypt',HERMES_DASHBOARD_BASIC_AUTH_PASSWORD=pw,HERMES_DASHBOARD_BASIC_AUTH_SECRET=pw+'-hermes-dashboard-secret-2026')
 subprocess.Popen(['hermes','gateway','run'],cwd='/tmp/hermes',env=env)
 for _ in range(180):
  try:
   socket.create_connection(('127.0.0.1',9120),1).close();break
  except OSError:time.sleep(1)
async def http_proxy(request):
 setup();body=await request.body();headers={k:v for k,v in request.headers.items() if k.lower() not in ('host','content-length','connection')}
 async with httpx.AsyncClient(follow_redirects=False,timeout=120) as c:
  r=await c.request(request.method,'http://127.0.0.1:9120/'+request.path_params['path'],params=request.query_params,headers=headers,content=body)
  headers=[(k.decode('latin-1'),v.decode('latin-1')) for k,v in r.headers.raw if k.decode('latin-1').lower() not in ('content-length','transfer-encoding','connection','content-encoding')]
  resp=Response(r.content,status_code=r.status_code)
  resp.raw_headers=[(k.encode('latin-1'),v.encode('latin-1')) for k,v in headers]
  return resp
async def ws_proxy(ws):
 setup();await ws.accept(subprotocol=(ws.scope.get('subprotocols') or [None])[0]);headers={k:v for k,v in ws.headers.items() if k.lower() not in ('host','connection','upgrade','sec-websocket-key','sec-websocket-version','sec-websocket-extensions')}
 url='ws://127.0.0.1:9120/'+ws.path_params['path']+('?'+ws.url.query if ws.url.query else '')
 async with websockets.connect(url,additional_headers=headers,max_size=None,subprotocols=ws.scope.get('subprotocols') or None) as up:
  async def a():
   try:
    while True:await up.send(await ws.receive_text())
   except Exception:pass
  async def b():
   try:
    async for m in up:await ws.send_text(m if isinstance(m,str) else m.decode())
   except Exception:pass
  await asyncio.wait([asyncio.create_task(a()),asyncio.create_task(b())],return_when=asyncio.FIRST_COMPLETED)
web=Starlette(routes=[WebSocketRoute('/{path:path}',ws_proxy),Route('/{path:path}',http_proxy,methods=['GET','POST','PUT','PATCH','DELETE','OPTIONS','HEAD'])])
@app.function(image=image,secrets=[secret],cpu=1,memory=2048,min_containers=0,scaledown_window=300,timeout=86400,max_containers=1)
@modal.asgi_app()
def serve():
 setup();return web
