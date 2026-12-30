import os, subprocess, modal
app=modal.App('hermes-agent')
image=modal.Image.from_registry('nousresearch/hermes-agent:v1.1.2').dockerfile_commands(['ENTRYPOINT []','CMD []'])
volume=modal.Volume.from_name('hermes-home2',create_if_missing=True)
secret=modal.Secret.from_dict({k:os.environ[k] for k in ('FREEAI_API_KEY','HERMES_DASHBOARD_PASSWORD') if os.environ.get(k)})
@app.function(image=image,secrets=[secret],cpu=1,memory=2048,min_containers=0,scaledown_window=300,timeout=86400,max_containers=1)
@modal.web_server(9120,startup_timeout=180)
def serve():
 pw=os.environ.get('HERMES_DASHBOARD_PASSWORD','')
 os.makedirs('/tmp/hermes',exist_ok=True)
 os.chmod('/tmp/hermes',0o777)
 open('/tmp/hermes/config.yaml','w').write('model:\n  default: auto/coding:free\n  provider: custom\n  base_url: https://www.freeai.com/api/v1\n  key_env: FREEAI_API_KEY\nwebapp:\n  enabled: true\n  host: 0.0.0.0\n  port: 9120\n  public_url: https://seedeey--hermes-agent-serve.us-east.modal.run\ndashboard:\n  trusted_proxies: [\'0.0.0.0/0\',\'::/0\']\n  basic_auth:\n    username: rookiecrypt\n')
 env=dict(os.environ,HERMES_HOME='/tmp/hermes',API_SERVER_ENABLED='true',API_SERVER_KEY=pw+'-hermes-api-server-key-2026',HERMES_DASHBOARD_BASIC_AUTH_USERNAME='rookiecrypt',HERMES_DASHBOARD_BASIC_AUTH_PASSWORD=pw,HERMES_DASHBOARD_BASIC_AUTH_SECRET=pw+'-hermes-dashboard-secret-2026')
 subprocess.Popen(['hermes','gateway','run'],cwd='/tmp/hermes',env=env)
