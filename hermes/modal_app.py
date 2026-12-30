import os, subprocess, modal
app=modal.App('hermes-agent')
image=modal.Image.from_registry('nousresearch/hermes-agent:v1.1.2')
volume=modal.Volume.from_name('hermes-home',create_if_missing=True)
secret=modal.Secret.from_dict({k:os.environ[k] for k in ('FREEAI_API_KEY','HERMES_DASHBOARD_PASSWORD') if os.environ.get(k)})
@app.function(image=image,volumes={'/opt/data':volume},secrets=[secret],cpu=1,memory=2048,min_containers=0,scaledown_window=300,timeout=86400,max_containers=1)
@modal.web_server(9120,startup_timeout=180)
def serve():
 os.makedirs('/opt/data',exist_ok=True)
 open('/opt/data/config.yaml','w').write('model:\n  default: auto/coding:free\n  provider: custom\n  base_url: https://www.freeai.com/api/v1\n  key_env: FREEAI_API_KEY\nwebapp:\n  enabled: true\n  host: 0.0.0.0\n  port: 9120\n  public_url: https://seedeey--hermes-agent-serve.us-east.modal.run\ndashboard:\n  basic_auth:\n    username: rookiecrypt\n')
 env=dict(os.environ,HERMES_HOME='/opt/data',HERMES_DASHBOARD_BASIC_AUTH_USERNAME='rookiecrypt',HERMES_DASHBOARD_BASIC_AUTH_PASSWORD=os.environ.get('HERMES_DASHBOARD_PASSWORD',''),HERMES_DASHBOARD_BASIC_AUTH_SECRET=os.environ.get('HERMES_DASHBOARD_PASSWORD','')+'-hermes-secret')
 subprocess.Popen(['hermes','gateway','run'],cwd='/opt/data',env=env)
