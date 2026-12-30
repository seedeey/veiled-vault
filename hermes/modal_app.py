import os, subprocess, modal
app=modal.App('hermes-agent')
image=(modal.Image.debian_slim(python_version='3.12').apt_install('git','curl','ripgrep','ffmpeg','nodejs','npm').pip_install('hermes-agent==0.19.0'))
volume=modal.Volume.from_name('hermes-home',create_if_missing=True)
secret=modal.Secret.from_dict({k:os.environ[k] for k in ('FREEAI_API_KEY','HERMES_DASHBOARD_PASSWORD') if os.environ.get(k)})
@app.function(image=image,volumes={'/root/.hermes':volume},secrets=[secret],cpu=0.5,memory=1024,min_containers=0,scaledown_window=300,timeout=86400,max_containers=1)
@modal.web_server(9120,startup_timeout=120)
def serve():
 pw=os.environ.get('HERMES_DASHBOARD_PASSWORD','')
 open('/root/.hermes/config.yaml','w').write('model:\n  default: auto/coding:free\n  provider: custom\n  base_url: https://www.freeai.com/api/v1\n  key_env: FREEAI_API_KEY\ndashboard:\n  public_url: https://seedeey--hermes-agent-serve.us-east.modal.run\n  basic_auth:\n    username: rookiecrypt\n')
 env=dict(os.environ,API_SERVER_ENABLED='true',API_SERVER_KEY=pw+'-hermes-api-server-key-2026',API_SERVER_HOST='127.0.0.1',API_SERVER_PORT='8642',HERMES_DASHBOARD_BASIC_AUTH_USERNAME='rookiecrypt',HERMES_DASHBOARD_BASIC_AUTH_PASSWORD=pw,HERMES_DASHBOARD_BASIC_AUTH_SECRET=pw+'-hermes-dashboard-secret-2026')
 subprocess.Popen(['hermes','gateway','run'],cwd='/root',env=env)
 subprocess.Popen(['hermes','dashboard','--host','0.0.0.0','--port','9120','--no-open','--skip-build'],cwd='/root',env=env)
