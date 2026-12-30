import os, modal
app=modal.App('hermes-agent')
image=(modal.Image.debian_slim(python_version='3.12').apt_install('git','curl','ripgrep','ffmpeg','nodejs','npm').pip_install('hermes-agent==0.19.0'))
volume=modal.Volume.from_name('hermes-home',create_if_missing=True)
secret=modal.Secret.from_dict({k:os.environ[k] for k in ['FREEAI_API_KEY','HERMES_DASHBOARD_PASSWORD'] if k in os.environ})
@app.function(image=image,volumes={'/root/.hermes':volume},secrets=[secret],cpu=0.5,memory=1024,min_containers=0,scaledown_window=300,timeout=86400,max_containers=1)
@modal.web_server(9120,startup_timeout=120)
def serve():
    import subprocess,pathlib
    home=pathlib.Path('/root/.hermes'); home.mkdir(exist_ok=True)
    (home/'config.yaml').write_text('model:\n  default: auto/coding:free\n  provider: custom\n  base_url: https://www.freeai.com/api/v1\n  key_env: FREEAI_API_KEY\ndashboard:\n  basic_auth:\n    username: rookiecrypt\n')
    env=dict(os.environ); env.update({'HERMES_DASHBOARD_BASIC_AUTH_USERNAME':'rookiecrypt','HERMES_DASHBOARD_BASIC_AUTH_PASSWORD':os.environ.get('HERMES_DASHBOARD_PASSWORD',''),'API_SERVER_ENABLED':'true','API_SERVER_KEY':os.environ.get('HERMES_DASHBOARD_PASSWORD','')})
    subprocess.Popen(['hermes','gateway','run'],env=env,cwd='/root')
    subprocess.Popen(['hermes','dashboard','--host','0.0.0.0','--port','9120','--no-open','--skip-build'],env=env,cwd='/root')
